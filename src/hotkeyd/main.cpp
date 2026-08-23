// pipecast-hotkeyd — служба, которая слышит клавиатуру и рассказывает
// Pipecast только о тех клавишах, которые ты сам назначил.
//
// Зачем она вообще нужна
// ----------------------
// На Wayland приложение не может слушать клавиатуру само, а глобальные
// клавиши через портал композитор ЗАБИРАЕТ СЕБЕ: нажал — сработало
// действие, но в текст ничего не попало. Клавиша, повешенная на «стоп
// всех звуков», перестаёт печататься во всей системе.
//
// Здесь другой путь. Служба читает /dev/input напрямую и получает КОПИЮ
// потока событий: композитор в это же время как ни в чём не бывало
// доставляет нажатие в окно с фокусом. Клавиша и действие выполняет,
// и печатает — как в Soundpad под Windows.
//
// Почему это отдельная программа, а не часть Pipecast
// ---------------------------------------------------
// Чтение /dev/input — это чтение всего, что ты набираешь, включая пароли.
// Такое право нельзя выдавать целому приложению на Qt с сетью, разбором
// чужих файлов и парой десятков зависимостей. Поэтому право живёт здесь:
// без Qt, без сети, без единой зависимости сверх libc, в объёме, который
// можно прочитать за один присест.
//
// Что служба обещает
// ------------------
//   • Наружу уходят только те коды клавиш, которые клиент явно попросил
//     через WATCH. Всё остальное читается и молча выбрасывается.
//   • Исключение одно: режим LEARN, чтобы назначить клавишу нажатием.
//     Он включается по явному действию пользователя, отдаёт РОВНО одно
//     нажатие и гаснет сам через 10 секунд.
//   • Подключиться может только хозяин сессии, ради которого служба
//     поставлена: uid проверяется у сокета, а не со слов клиента.
//   • Никакой записи на диск. Историю нажатий хранить негде.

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
/// 2 — в DOWN добавилось состояние Num Lock.
constexpr int         kProtocol    = 2;
/// Сколько ждём нажатия в режиме назначения клавиши.
constexpr int         kLearnTimeoutSec = 10;
/// Как часто перечитываем список устройств. Клавиатуру могли воткнуть
/// или выдернуть; опрос надёжнее уведомлений тем, что не умеет их
/// пропустить.
constexpr int         kRescanMs = 2000;

volatile sig_atomic_t g_stop = 0;

void onSignal(int) { g_stop = 1; }

int64_t nowSec()
{
    struct timespec ts {};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec;
}

// --- устройства ввода ------------------------------------------------------

struct Device {
    int         fd = -1;
    std::string node;
    /// Есть ли у этого узла лампочка Num Lock.
    ///
    /// Клавиатура выставляет несколько устройств сразу: основное с
    /// лампочками и отдельные для мультимедийных клавиш, а иногда и
    /// второе «Keyboard» без них. Нажатие может прийти с любого, и
    /// спрашивать лампочку у отправителя нельзя — её там просто нет.
    bool        hasNumLockLed = false;
};

bool hasBit(const unsigned long *bits, int bit)
{
    constexpr int kBitsPerLong = 8 * sizeof(unsigned long);
    return (bits[bit / kBitsPerLong] >> (bit % kBitsPerLong)) & 1ul;
}

/// Клавиатура ли это. Мышь тоже сообщает EV_KEY (кнопки), поэтому
/// проверяем наличие обычных буквенных клавиш — по ним видно настоящую
/// клавиатуру.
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

void rescanDevices(std::vector<Device> &devices)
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

        if (known.count(node)) {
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

    // Выдернутые устройства убираем, иначе poll() будет вечно возвращать
    // на них ошибку и крутить цикл вхолостую.
    for (auto it = devices.begin(); it != devices.end();) {
        if (present.count(it->node)) {
            ++it;
        } else {
            close(it->fd);
            it = devices.erase(it);
        }
    }
}

/// Горит ли лампочка Num Lock.
///
/// Спрашиваем у ядра каждый раз, а не считаем нажатия KEY_NUMLOCK: за
/// состоянием следит ещё и композитор, лампочку переключают другие
/// клавиатуры и она переживает перезапуск службы. Свой счётчик рано или
/// поздно разошёлся бы с действительностью, а ioctl стоит копейки.
///
/// Обходим ВСЕ устройства с лампочкой, а не то, с которого пришло
/// нажатие. Одна клавиатура выставляет несколько узлов: у Rockfall 2
/// лампочки на event5, а клавиши приходят и с event8, где их нет, — и
/// вопрос отправителю всегда давал «выключен». Из-за этого весь цифровой
/// блок молча не срабатывал.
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

    // Лампочки нет ни у кого — например, ноутбук с нампадом по Fn.
    // Считаем, что включён: иначе клавиши молча перестали бы работать,
    // и причину было бы не найти.
    return !anyWithLed;
}

// --- модификаторы ----------------------------------------------------------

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

// --- клиент ----------------------------------------------------------------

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
    // MSG_NOSIGNAL: отвалившийся клиент не должен убивать службу SIGPIPE.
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
            // Только для тестов: без него службу не проверить, не будучи
            // root-ом. В systemd-юните путь по умолчанию.
            socketPath = argv[++i];
        } else if (std::strcmp(argv[i], "--uid") == 0 && i + 1 < argc) {
            allowedUid = uid_t(std::strtoul(argv[++i], nullptr, 10));
            haveUid    = true;
        } else if (std::strcmp(argv[i], "--user") == 0 && i + 1 < argc) {
            if (const passwd *pw = getpwnam(argv[++i])) {
                allowedUid = pw->pw_uid;
                haveUid    = true;
            } else {
                std::fprintf(stderr, "pipecast-hotkeyd: нет такого пользователя: %s\n", argv[i]);
                return 1;
            }
        }
    }

    if (!haveUid) {
        std::fprintf(stderr,
                     "pipecast-hotkeyd: обязателен --uid N или --user ИМЯ.\n"
                     "Без этого непонятно, кому разрешено подключаться,\n"
                     "а пускать кого попало к клавиатуре нельзя.\n");
        return 1;
    }

    // sigaction, а не signal(): glibc ставит обработчики с SA_RESTART, и
    // тогда poll() после сигнала просто продолжает ждать. Служба замечала
    // бы остановку только по истечении таймаута — до двух секунд на ровном
    // месте при каждом systemctl stop.
    struct sigaction sa {};
    sa.sa_handler = onSignal;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;
    sigaction(SIGINT, &sa, nullptr);
    sigaction(SIGTERM, &sa, nullptr);
    signal(SIGPIPE, SIG_IGN);

    // --- сокет -------------------------------------------------------------
    ::unlink(socketPath.c_str());

    const int listenFd = socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (listenFd < 0) {
        std::perror("socket");
        return 1;
    }

    sockaddr_un addr {};
    addr.sun_family = AF_UNIX;
    std::strncpy(addr.sun_path, socketPath.c_str(), sizeof(addr.sun_path) - 1);

    // Права выставляем ДО bind(), маской: иначе сокет на короткое время
    // появляется в /run открытым для всех. Окна быть не должно вообще.
    const mode_t oldMask = umask(0177);
    const int bound = bind(listenFd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr));
    umask(oldMask);

    if (bound < 0) {
        std::perror("bind");
        return 1;
    }

    // Порядок важен: сначала права, потом владелец.
    //
    // После chown файл принадлежит уже не нам, а chmod на чужой файл
    // требует CAP_FOWNER — которого у службы намеренно нет. Сделав
    // наоборот, мы получали «chmod: Operation not permitted» и сокет
    // оставался открытым на чтение всей машине.
    if (chmod(socketPath.c_str(), 0600) < 0) {
        std::perror("chmod");
    }
    // Сокет виден только хозяину. Проверка uid при подключении всё равно
    // есть, но пусть и права на файле говорят то же самое.
    if (chown(socketPath.c_str(), allowedUid, gid_t(-1)) < 0) {
        std::perror("chown");
    }

    if (listen(listenFd, 4) < 0) {
        std::perror("listen");
        return 1;
    }

    std::vector<Device> devices;
    std::vector<Client> clients;
    rescanDevices(devices);

    if (devices.empty()) {
        std::fprintf(stderr, "pipecast-hotkeyd: клавиатур не найдено, жду появления\n");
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

        // Запоминаем, сколько всего попало в fds. Ниже мы принимаем новые
        // подключения, и clients вырастет — а строки в fds для новичков
        // нет. Без этих двух чисел перебор уходил за границу массива,
        // читал оттуда мусор и по случайному флагу «есть данные» закрывал
        // только что подключившегося клиента. Выглядело как «приложение
        // соединяется и тут же отваливается».
        const size_t polledDevices = devices.size();
        const size_t polledClients = clients.size();

        const int ready = poll(fds.data(), fds.size(), kRescanMs);
        if (ready < 0 && errno != EINTR) {
            std::perror("poll");
            break;
        }

        // --- новые подключения ---------------------------------------------
        if (fds[0].revents & POLLIN) {
            while (true) {
                const int fd = accept4(listenFd, nullptr, nullptr, SOCK_NONBLOCK | SOCK_CLOEXEC);
                if (fd < 0) {
                    break;
                }

                // Кто подключился, спрашиваем у ядра, а не у клиента.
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

        // --- события клавиатуры --------------------------------------------
        // Индексы считаем от polledDevices/polledClients, а не от текущих
        // размеров: за время этого прохода clients могли вырасти.
        for (size_t i = 0; i < polledDevices; ++i) {
            if (!(fds[1 + i].revents & POLLIN)) {
                continue;
            }

            input_event events[64];
            const ssize_t got = read(devices[i].fd, events, sizeof(events));
            if (got < ssize_t(sizeof(input_event))) {
                continue;
            }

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

                // value: 0 — отпустили, 1 — нажали, 2 — автоповтор.
                // Повтор нам не нужен: зажатая клавиша не должна сыпать
                // звуками десять раз в секунду.
                if (ev.value != 1) {
                    continue;
                }

                // Состояние Num Lock — по всем устройствам сразу, см.
                // numLockOn(): у отправителя нажатия лампочки может не быть.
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
                    // Вот здесь и заканчивается доступ к клавиатуре: код,
                    // которого нет в списке, дальше этой строчки не идёт.
                    if (c.watched.count(ev.code)) {
                        send(c, down);
                    }
                }
            }
        }

        // --- команды клиентов ----------------------------------------------
        // Разбираем только тех, кто был в fds на момент poll(). Принятые
        // только что подождут следующего круга: строки в fds у них нет,
        // и спрашивать её неоткуда.
        std::vector<size_t> dead;
        for (size_t i = 0; i < polledClients; ++i) {
            if (!(fds[1 + polledDevices + i].revents & (POLLIN | POLLHUP | POLLERR))) {
                continue;
            }

            char          buf[512];
            const ssize_t got = read(clients[i].fd, buf, sizeof(buf));
            if (got <= 0) {
                dead.push_back(i);
                continue;
            }

            clients[i].inbox.append(buf, size_t(got));
            size_t nl;
            while ((nl = clients[i].inbox.find('\n')) != std::string::npos) {
                const std::string line = clients[i].inbox.substr(0, nl);
                clients[i].inbox.erase(0, nl + 1);
                handleCommand(clients[i], line);
            }

            // Разросшийся буфер без перевода строки — либо мусор, либо
            // попытка накормить службу до отвала.
            if (clients[i].inbox.size() > 4096) {
                clients[i].inbox.clear();
            }
        }

        // Убираем отвалившихся с конца: так индексы оставшихся не едут.
        for (auto it = dead.rbegin(); it != dead.rend(); ++it) {
            close(clients[*it].fd);
            clients.erase(clients.begin() + long(*it));
        }

        // --- время ----------------------------------------------------------
        const int64_t now = nowSec();

        for (Client &c : clients) {
            if (c.learning && now >= c.learnUntil) {
                c.learning = false;
                send(c, "TIMEOUT");
            }
        }

        if (now - lastRescan >= kRescanMs / 1000) {
            lastRescan = now;
            rescanDevices(devices);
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
