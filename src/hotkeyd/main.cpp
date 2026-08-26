// pipecast-hotkeyd — the service that hears the keyboard and tells
// Pipecast only about the keys you assigned yourself.
//
// Why it is needed at all
// -----------------------
// On Wayland an application cannot listen to the keyboard itself, and with
// global keys through the portal the compositor TAKES THE KEY FOR ITSELF:
// you press it, the action fires, but nothing reaches the text. A key
// bound to "stop all sounds" stops typing anywhere in the system.
//
// This takes another road. The service reads /dev/input directly and gets
// a COPY of the event stream: meanwhile the compositor delivers the press
// to the focused window as if nothing had happened. The key both performs
// the action and types — as in Soundpad on Windows.
//
// Why this is a separate program rather than part of Pipecast
// -----------------------------------------------------------
// Reading /dev/input means reading everything you type, passwords
// included. Such a right cannot be handed to a whole Qt application with
// networking, parsing of other people's files and a couple of dozen
// dependencies. So the right lives here: no Qt, no network, not a single
// dependency beyond libc, in a volume that can be read in one sitting.
//
// What the service promises
// -------------------------
//   • Only the key codes the client explicitly asked for through WATCH
//     ever leave it. Everything else is read and silently thrown away.
//   • There is one exception: LEARN mode, for assigning a key by pressing
//     it. It is switched on by an explicit action of the user, gives back
//     EXACTLY one press, and goes out by itself after 10 seconds.
//   • Only the owner of the session the service was installed for may
//     connect: the uid is checked at the socket, not taken on the client's
//     word.
//   • Nothing is written to disk. There is nowhere to keep a history of
//     presses.

#include <linux/input.h>

#include <dirent.h>
#include <fcntl.h>
#include <grp.h>
#include <poll.h>
#include <pwd.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <set>
#include <string>
#include <vector>

namespace {

constexpr const char *kSocketPath  = "/run/pipecast/hotkeyd.sock";
/// 2 — the state of Num Lock was added to DOWN.
constexpr int         kProtocol    = 2;
/// How long we wait for a press in key-assignment mode.
constexpr int         kLearnTimeoutSec = 10;
/// How often the device list is reread. A keyboard may have been plugged
/// in or pulled out; polling is more reliable than notifications in that
/// it cannot miss any.
constexpr int         kRescanMs = 2000;
/// How many fruitless turns in a row count as a busy loop. A burst of a
/// few is normal — a device woken and read by someone else, a client that
/// closed between poll() and read().
constexpr int         kIdleSpinLimit = 200;

volatile sig_atomic_t g_stop = 0;

void onSignal(int) { g_stop = 1; }

int64_t nowSec()
{
    struct timespec ts {};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec;
}

// --- input devices ---------------------------------------------------------

struct Device {
    int         fd = -1;
    std::string node;
    /// Whether this node has a Num Lock LED.
    ///
    /// A keyboard exposes several devices at once: the main one with the
    /// LEDs, separate ones for the multimedia keys, and sometimes a second
    /// "Keyboard" without them. A press can arrive from any of them, and
    /// the sender must not be asked about the LED — it simply does not
    /// have one.
    bool        hasNumLockLed = false;
};

bool hasBit(const unsigned long *bits, int bit)
{
    constexpr int kBitsPerLong = 8 * sizeof(unsigned long);
    return (bits[bit / kBitsPerLong] >> (bit % kBitsPerLong)) & 1ul;
}

/// Is this a keyboard? A mouse reports EV_KEY too (its buttons), so we
/// check for ordinary letter keys — those give a real keyboard away.
bool looksLikeKeyboard(int fd)
{
    unsigned long evbits[(EV_MAX + 63) / 64] = {};
    if (ioctl(fd, EVIOCGBIT(0, sizeof(evbits)), evbits) < 0 || !hasBit(evbits, EV_KEY)) {
        return false;
    }

    unsigned long keybits[(KEY_MAX + 63) / 64] = {};
    if (ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(keybits)), keybits) < 0) {
        return false;
    }

    return hasBit(keybits, KEY_A) && hasBit(keybits, KEY_Z) && hasBit(keybits, KEY_SPACE);
}

/// Rescan /dev/input, opening what is new and dropping what is gone.
///
/// `broken` holds the nodes that already turned out to be dead: they are
/// not opened again until they disappear from /dev/input. Without that
/// list a node stuck in an error state would be reopened every two
/// seconds, only to be closed again on the next pass.
void rescanDevices(std::vector<Device> &devices, std::set<std::string> &broken)
{
    std::set<std::string> known;
    for (const Device &d : devices) {
        known.insert(d.node);
    }

    DIR *dir = opendir("/dev/input");
    if (!dir) {
        return;
    }

    std::set<std::string> present;
    while (dirent *entry = readdir(dir)) {
        if (std::strncmp(entry->d_name, "event", 5) != 0) {
            continue;
        }
        const std::string node = std::string("/dev/input/") + entry->d_name;
        present.insert(node);

        if (known.count(node) || broken.count(node)) {
            continue;
        }

        const int fd = open(node.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) {
            continue;
        }
        if (!looksLikeKeyboard(fd)) {
            close(fd);
            continue;
        }

        unsigned long ledbits[(LED_MAX + 63) / 64] = {};
        const bool hasLed = ioctl(fd, EVIOCGBIT(EV_LED, sizeof(ledbits)), ledbits) >= 0
                         && hasBit(ledbits, LED_NUML);

        devices.push_back({fd, node, hasLed});
    }
    closedir(dir);

    // Devices that were pulled out are removed, or poll() would return an
    // error on them for ever and spin the loop for nothing.
    for (auto it = devices.begin(); it != devices.end();) {
        if (present.count(it->node)) {
            ++it;
        } else {
            close(it->fd);
            it = devices.erase(it);
        }
    }

    // A node that has gone gets a second chance: it may come back healthy
    // when the device is plugged in again.
    for (auto it = broken.begin(); it != broken.end();) {
        it = present.count(*it) ? std::next(it) : broken.erase(it);
    }
}

/// Is the Num Lock LED on?
///
/// We ask the kernel every time rather than counting KEY_NUMLOCK presses:
/// the compositor watches the state as well, other keyboards toggle the
/// LED, and it survives a restart of the service. A counter of our own
/// would sooner or later drift away from reality, while an ioctl costs
/// next to nothing.
///
/// We walk ALL devices that have the LED, not the one the press came from.
/// A single keyboard exposes several nodes: on the Rockfall 2 the LEDs are
/// on event5, while keys also arrive from event8, which has none — and
/// asking the sender always gave "off". Because of that the whole numeric
/// keypad silently failed to fire.
bool numLockOn(const std::vector<Device> &devices)
{
    bool anyWithLed = false;

    for (const Device &d : devices) {
        if (!d.hasNumLockLed) {
            continue;
        }
        anyWithLed = true;

        unsigned long leds[(LED_MAX + 63) / 64] = {};
        if (ioctl(d.fd, EVIOCGLED(sizeof(leds)), leds) >= 0 && hasBit(leds, LED_NUML)) {
            return true;
        }
    }

    // Nobody has the LED — a laptop with an Fn-layer numpad, for example.
    // We take it to be on: otherwise the keys would silently stop working
    // and the reason would be impossible to find.
    return !anyWithLed;
}

// --- modifiers -------------------------------------------------------------

enum Mods {
    ModShift = 1 << 0,
    ModCtrl  = 1 << 1,
    ModAlt   = 1 << 2,
    ModMeta  = 1 << 3,
};

int modBitFor(int code)
{
    switch (code) {
    case KEY_LEFTSHIFT:
    case KEY_RIGHTSHIFT: return ModShift;
    case KEY_LEFTCTRL:
    case KEY_RIGHTCTRL:  return ModCtrl;
    case KEY_LEFTALT:
    case KEY_RIGHTALT:   return ModAlt;
    case KEY_LEFTMETA:
    case KEY_RIGHTMETA:  return ModMeta;
    default:             return 0;
    }
}

// --- the client ------------------------------------------------------------

struct Client {
    int           fd = -1;
    std::string   inbox;
    std::set<int> watched;
    bool          learning   = false;
    int64_t       learnUntil = 0;
};

void send(Client &c, const std::string &line)
{
    const std::string payload = line + "\n";
    // MSG_NOSIGNAL: a client that dropped out must not kill the service
    // with SIGPIPE.
    ::send(c.fd, payload.data(), payload.size(), MSG_NOSIGNAL);
}

void handleCommand(Client &c, const std::string &line)
{
    if (line.rfind("WATCH", 0) == 0) {
        c.watched.clear();
        const char *p = line.c_str() + 5;
        while (*p) {
            char *end = nullptr;
            const long code = std::strtol(p, &end, 10);
            if (end == p) {
                ++p;
                continue;
            }
            if (code > 0 && code <= KEY_MAX) {
                c.watched.insert(int(code));
            }
            p = end;
        }
        send(c, "OK " + std::to_string(c.watched.size()));
        return;
    }

    if (line.rfind("LEARN", 0) == 0) {
        c.learning   = true;
        c.learnUntil = nowSec() + kLearnTimeoutSec;
        send(c, "OK");
        return;
    }

    if (line.rfind("CANCEL", 0) == 0) {
        c.learning = false;
        send(c, "OK");
        return;
    }

    send(c, "ERR unknown");
}

} // namespace

int main(int argc, char **argv)
{
    uid_t       allowedUid = 0;
    bool        haveUid    = false;
    std::string socketPath = kSocketPath;

    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--socket") == 0 && i + 1 < argc) {
            // For tests only: without it the service cannot be checked
            // without being root. The systemd unit uses the default
            // path.
            socketPath = argv[++i];
        } else if (std::strcmp(argv[i], "--uid") == 0 && i + 1 < argc) {
            allowedUid = uid_t(std::strtoul(argv[++i], nullptr, 10));
            haveUid    = true;
        } else if (std::strcmp(argv[i], "--user") == 0 && i + 1 < argc) {
            if (const passwd *pw = getpwnam(argv[++i])) {
                allowedUid = pw->pw_uid;
                haveUid    = true;
            } else {
                std::fprintf(stderr, "pipecast-hotkeyd: no such user: %s\n", argv[i]);
                return 1;
            }
        }
    }

    if (!haveUid) {
        std::fprintf(stderr,
                     "pipecast-hotkeyd: --uid N or --user NAME is mandatory.\n"
                     "Without it there is no telling who is allowed to connect,\n"
                     "and just anyone must not be let near the keyboard.\n");
        return 1;
    }

    // sigaction rather than signal(): glibc installs handlers with
    // SA_RESTART, and then poll() simply carries on waiting after a
    // signal. The service would only notice a stop once the timeout ran
    // out — up to two seconds out of nowhere on every systemctl stop.
    struct sigaction sa {};
    sa.sa_handler = onSignal;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;
    sigaction(SIGINT, &sa, nullptr);
    sigaction(SIGTERM, &sa, nullptr);
    signal(SIGPIPE, SIG_IGN);

    // --- the socket --------------------------------------------------------
    ::unlink(socketPath.c_str());

    const int listenFd = socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (listenFd < 0) {
        std::perror("socket");
        return 1;
    }

    sockaddr_un addr {};
    addr.sun_family = AF_UNIX;
    std::strncpy(addr.sun_path, socketPath.c_str(), sizeof(addr.sun_path) - 1);

    // The permissions are set BEFORE bind(), through the mask: otherwise
    // the socket appears in /run open to everyone for a brief moment.
    // There must be no window at all.
    const mode_t oldMask = umask(0177);
    const int bound = bind(listenFd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr));
    umask(oldMask);

    if (bound < 0) {
        std::perror("bind");
        return 1;
    }

    // The order matters: permissions first, owner second.
    //
    // After chown the file no longer belongs to us, and chmod on someone
    // else's file requires CAP_FOWNER — which the service deliberately
    // does not have. Doing it the other way round gave us "chmod:
    // Operation not permitted", and the socket stayed readable by the
    // whole machine.
    if (chmod(socketPath.c_str(), 0600) < 0) {
        std::perror("chmod");
    }
    // The socket is visible to its owner alone. The uid check on
    // connection is there regardless, but let the file's permissions say
    // the same thing.
    if (chown(socketPath.c_str(), allowedUid, gid_t(-1)) < 0) {
        std::perror("chown");
    }

    if (listen(listenFd, 4) < 0) {
        std::perror("listen");
        return 1;
    }

    std::vector<Device> devices;
    std::vector<Client> clients;
    // Nodes that are in /dev/input but do not work. Kept out of the
    // rescan so a dead node is not reopened every two seconds.
    std::set<std::string> broken;
    rescanDevices(devices, broken);

    /// Fruitless turns in a row, see the guard at the end of the loop.
    int idleSpins = 0;

    if (devices.empty()) {
        std::fprintf(stderr, "pipecast-hotkeyd: no keyboards found, waiting for one\n");
    }

    int  mods       = 0;
    auto lastRescan = nowSec();

    while (!g_stop) {
        std::vector<pollfd> fds;
        fds.push_back({listenFd, POLLIN, 0});
        for (const Device &d : devices) {
            fds.push_back({d.fd, POLLIN, 0});
        }
        for (const Client &c : clients) {
            fds.push_back({c.fd, POLLIN, 0});
        }

        // Remember how much went into fds altogether. Below we accept new
        // connections and clients grows — but there is no row in fds for
        // the newcomers. Without these two numbers the loop ran past the
        // end of the array, read rubbish from there, and on a random "data
        // available" flag closed the client that had only just connected.
        // It looked like "the application connects and drops out at
        // once".
        const size_t polledDevices = devices.size();
        const size_t polledClients = clients.size();

        const int ready = poll(fds.data(), fds.size(), kRescanMs);
        if (ready < 0 && errno != EINTR) {
            std::perror("poll");
            break;
        }

        // Did this turn do anything at all? A turn on which poll() reported
        // readiness and nothing came of it is the signature of a busy
        // loop — see the guard at the end of the loop.
        bool progress = (ready == 0);

        // --- new connections -----------------------------------------------
        if (fds[0].revents & POLLIN) {
            progress = true;
            while (true) {
                const int fd = accept4(listenFd, nullptr, nullptr, SOCK_NONBLOCK | SOCK_CLOEXEC);
                if (fd < 0) {
                    break;
                }

                // Who connected is asked of the kernel, not of the client.
                ucred cred {};
                socklen_t len = sizeof(cred);
                if (getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &cred, &len) < 0
                    || cred.uid != allowedUid) {
                    close(fd);
                    continue;
                }

                Client c;
                c.fd = fd;
                send(c, "HELLO " + std::to_string(kProtocol));
                clients.push_back(std::move(c));
            }
        }

        // --- keyboard events -----------------------------------------------
        // The indices are counted from polledDevices/polledClients rather
        // than from the current sizes: clients may have grown during this
        // pass.
        // Devices that turned out to be dead during this pass. They are
        // removed after the loop, from the end, so the indices of the rest
        // do not shift under us.
        std::vector<size_t> deadDevices;

        for (size_t i = 0; i < polledDevices; ++i) {
            const short revents = fds[1 + i].revents;
            if (revents == 0) {
                continue;
            }

            // A node that is still in /dev/input but no longer works.
            //
            // This is what burned a whole core for two hours: poll()
            // reports the error immediately, every time, and the branch
            // below used to skip it and go round again — a hundred
            // thousand system calls a second, with a game stuttering next
            // to it. Removing the node from /dev/input is not enough as a
            // cure: the file stays in place while the device behind it is
            // gone. That happens routinely with the virtual keyboards that
            // screen recorders and key remappers create through uinput.
            if (revents & (POLLERR | POLLHUP | POLLNVAL)) {
                deadDevices.push_back(i);
                continue;
            }

            if (!(revents & POLLIN)) {
                continue;
            }

            input_event events[64];
            const ssize_t got = read(devices[i].fd, events, sizeof(events));
            if (got < 0) {
                // EAGAIN is normal: poll said there was data, another read
                // took it. Anything else means the device is gone — ENODEV
                // after an unplug, for instance.
                if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) {
                    deadDevices.push_back(i);
                }
                continue;
            }
            if (got == 0) {
                // End of file on an input device means it has been
                // detached. The descriptor stays readable for ever after
                // that, so skipping the turn here would spin the loop just
                // as an ignored POLLERR does.
                deadDevices.push_back(i);
                continue;
            }
            if (got < ssize_t(sizeof(input_event))) {
                continue;
            }

            progress = true;

            const size_t count = size_t(got) / sizeof(input_event);
            for (size_t e = 0; e < count; ++e) {
                const input_event &ev = events[e];
                if (ev.type != EV_KEY) {
                    continue;
                }

                if (const int bit = modBitFor(ev.code)) {
                    if (ev.value == 0) {
                        mods &= ~bit;
                    } else {
                        mods |= bit;
                    }
                    continue;
                }

                // value: 0 — released, 1 — pressed, 2 — auto-repeat.
                // We do not want the repeat: a held key must not pour out
                // sounds ten times a second.
                if (ev.value != 1) {
                    continue;
                }

                // The Num Lock state comes from all devices at once, see
                // numLockOn(): the sender of the press may have no LED.
                const int numLock = numLockOn(devices) ? 1 : 0;

                const std::string tail = std::to_string(ev.code) + " "
                                       + std::to_string(mods) + " "
                                       + std::to_string(numLock);
                const std::string down    = "DOWN " + tail;
                const std::string learned = "LEARNED " + tail;

                for (Client &c : clients) {
                    if (c.learning) {
                        c.learning = false;
                        send(c, learned);
                        continue;
                    }
                    // This is where access to the keyboard ends: a code
                    // that is not in the list goes no further than this
                    // line.
                    if (c.watched.count(ev.code)) {
                        send(c, down);
                    }
                }
            }
        }

        // From the end, so the indices of the rest stay valid. The node
        // goes on the broken list: rescanDevices() would otherwise open it
        // again two seconds later and we would be back here.
        for (auto it = deadDevices.rbegin(); it != deadDevices.rend(); ++it) {
            progress = true;
            Device &d = devices[*it];
            std::fprintf(stderr, "pipecast-hotkeyd: %s stopped working, dropping it\n",
                         d.node.c_str());
            broken.insert(d.node);
            close(d.fd);
            devices.erase(devices.begin() + long(*it));
        }

        // --- client commands -----------------------------------------------
        // We only handle those who were in fds at the time of poll().
        // Those just accepted will wait for the next round: they have no
        // row in fds, and there is nowhere to ask for one.
        std::vector<size_t> dead;
        for (size_t i = 0; i < polledClients; ++i) {
            if (!(fds[1 + polledDevices + i].revents & (POLLIN | POLLHUP | POLLERR))) {
                continue;
            }

            char          buf[512];
            const ssize_t got = read(clients[i].fd, buf, sizeof(buf));
            if (got <= 0) {
                dead.push_back(i);
                progress = true;   // the client left — the state changed
                continue;
            }

            progress = true;
            clients[i].inbox.append(buf, size_t(got));
            size_t nl;
            while ((nl = clients[i].inbox.find('\n')) != std::string::npos) {
                const std::string line = clients[i].inbox.substr(0, nl);
                clients[i].inbox.erase(0, nl + 1);
                handleCommand(clients[i], line);
            }

            // A buffer that has grown with no newline in it is either
            // rubbish or an attempt to stuff the service full.
            if (clients[i].inbox.size() > 4096) {
                clients[i].inbox.clear();
            }
        }

        // Those that dropped out are removed from the end: that way the
        // indices of the rest do not shift.
        for (auto it = dead.rbegin(); it != dead.rend(); ++it) {
            close(clients[*it].fd);
            clients.erase(clients.begin() + long(*it));
        }

        // --- time -------------------------------------------------------------
        const int64_t now = nowSec();

        for (Client &c : clients) {
            if (c.learning && now >= c.learnUntil) {
                c.learning = false;
                send(c, "TIMEOUT");
            }
        }

        if (now - lastRescan >= kRescanMs / 1000) {
            lastRescan = now;
            rescanDevices(devices, broken);
        }

        // Last line of defence against a busy loop.
        //
        // Above, every way a descriptor is known to go bad is handled. This
        // is for the one nobody has thought of yet: a service running as
        // root must not be able to burn a core, whatever it runs into. If
        // poll() keeps reporting readiness and nothing ever comes of it, we
        // say so once and start sleeping — the loop stays alive and
        // responsive, but takes a few per cent of a core instead of all of
        // it.
        if (progress) {
            idleSpins = 0;
        } else if (++idleSpins > kIdleSpinLimit) {
            if (idleSpins == kIdleSpinLimit + 1) {
                std::fprintf(stderr,
                             "pipecast-hotkeyd: poll() keeps waking with nothing to do, "
                             "throttling; something is wrong with an input device\n");
            }
            usleep(20 * 1000);
        }
    }

    for (Client &c : clients) {
        close(c.fd);
    }
    for (Device &d : devices) {
        close(d.fd);
    }
    close(listenFd);
    ::unlink(socketPath.c_str());
    return 0;
}
