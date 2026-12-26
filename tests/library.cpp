// The files, the settings and everything else that needs no window.
//
// Most tests here are defects that really were in the program.

#include "support.h"

#include "audio/LoudnessMeter.h"
#include "audio/Spectrum.h"
#include "audio/WaveCache.h"
#include "core/Search.h"
#include "core/SingleInstance.h"
#include "core/Support.h"
#include "input/HotkeyClient.h"
#include "input/KeyNames.h"
#include "net/SoundCatalog.h"
#include "net/UpdateChecker.h"
#include "net/Updater.h"

#include <KConfigGroup>
#include <KSharedConfig>

#include <QDateTime>
#include <QElapsedTimer>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QThread>

#include <map>

using namespace sp;

class Library : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void initTestCase() { QStandardPaths::setTestModeEnabled(!haveSound()); }

    /// Only what was there at the last scan used to survive.
    void categoryRenameKeepsFreshCuePoints()
    {
        QTemporaryDir dir;
        QDir(dir.path()).mkdir("Memes");
        writeWav(dir.filePath("Memes/one.wav"), 300);
        SoundLibrary library;
        library.setRootPath(dir.path());
        library.find(dir.filePath("Memes/one.wav"))->addCuePoint({QStringLiteral("drop"), 100});
        QVERIFY(library.renameCategory(QStringLiteral("Memes"), QStringLiteral("Jokes")));
        Sound *moved = library.find(dir.filePath("Jokes/one.wav"));
        QVERIFY(moved);
        QCOMPARE(moved->cuePoints().size(), 1);
    }

    static QString contentsOf(const char *file)
    {
        QFile f(QStringLiteral(PIPECAST_SOURCE "/") + QLatin1String(file));
        return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
    }

    /// One version, written in three places by hand.
    void versionIsTheSameEverywhere()
    {
        const QString version = QStringLiteral(PIPECAST_VERSION);
        const QString card = contentsOf("data/io.github.pipecast.metainfo.xml");
        const QRegularExpressionMatch newest =
            QRegularExpression(QStringLiteral("<release version=\"([^\"]+)\"")).match(card);
        QCOMPARE(newest.captured(1), version);
        QVERIFY(contentsOf("packaging/aur/pipecast/PKGBUILD").contains(QStringLiteral("\npkgver=%1\n").arg(version)));
        QVERIFY(contentsOf("packaging/aur/pipecast/.SRCINFO").contains(QStringLiteral("pkgver = %1\n").arg(version)));
    }

    /// Money sent to a page that is not his any more would be gone, and nobody would
    /// find out: the places are the same wherever they are named.
    void thanksGoToTheSamePlaceFromEverywhere()
    {
        QVERIFY(!Support::places().isEmpty());
        QStringList known;
        for (const Support::Place &place : std::as_const(Support::places())) {
            QVERIFY2(place.url.isValid() && place.url.scheme() == QStringLiteral("https"), qPrintable(place.name));
            known << place.url.toString();
        }
        const QString github = contentsOf(".github/FUNDING.yml");
        const QString card = contentsOf("data/io.github.pipecast.metainfo.xml");
        for (const Support::Place &place : std::as_const(Support::places())) {
            const QString link = QStringLiteral("[%1](%2)").arg(place.name, place.url.toString());
            QVERIFY2(contentsOf("README.md").contains(link), qPrintable(link));
            QVERIFY2(contentsOf("README.ru.md").contains(link), qPrintable(link));
            QVERIFY(github.contains(QLatin1Char('"') + place.url.toString() + QLatin1Char('"')));
        }
        // And no other one is named there.
        static const QRegularExpression address(QStringLiteral("\"(https://[^\"]+)\""));
        for (const QRegularExpressionMatch &match : address.globalMatch(github)) {
            QVERIFY2(known.contains(match.captured(1)), qPrintable(match.captured(1)));
        }
        static const QRegularExpression donation(QStringLiteral("<url type=\"donation\">([^<]+)</url>"));
        QCOMPARE(donation.match(card).captured(1), known.first());
    }

    /// Everything is translated, and the user is addressed as one addresses
    /// somebody one does not know.
    void russianIsCompleteAndPolite()
    {
        const QString text = contentsOf("translations/pipecast_ru.ts");
        QVERIFY(text.size() > 10000);
        QVERIFY(!text.contains(QStringLiteral("type=\"unfinished\"")));
        static const QRegularExpression familiar(QStringLiteral(
            "(?<![а-яё])(ты|тебя|тебе|тобой|твой|твоя|твоё|твои|твоего|твоей|твоим|твоём|твою|нажми|выбери|введи|"
            "включи|проверь|укажи|поставь|скачай|брось|напиши|потяни|найди|попробуй|слышишь|печатай)(?![а-яё])"),
            QRegularExpression::CaseInsensitiveOption | QRegularExpression::UseUnicodePropertiesOption);
        static const QRegularExpression ofItself(QStringLiteral("^\\W*[а-яё]+([аеоуя]ю|лю|ню|рю|юсь|[жчшщ]у)(?![а-яё])"),
            QRegularExpression::CaseInsensitiveOption | QRegularExpression::UseUnicodePropertiesOption);
        static const QRegularExpression translation(QStringLiteral("<translation>(.*?)</translation>"),
                                                    QRegularExpression::DotMatchesEverythingOption);
        for (auto it = translation.globalMatch(text); it.hasNext();) {
            const QString words = it.next().captured(1);
            QVERIFY2(!familiar.match(words).hasMatch(), qPrintable(words));
            // What is going on is named, the program does not speak of itself:
            // "a build", not "I am building".
            QVERIFY2(!ofItself.match(words).hasMatch(), qPrintable(words));
        }
        // No long dashes in what the program says, in either language.
        static const QRegularExpression said(QStringLiteral("<(?:source|translation)>([^<]*[—–][^<]*)<"));
        const QRegularExpressionMatch dash = said.match(text);
        QVERIFY2(!dash.hasMatch(), qPrintable(dash.captured(1)));
    }

    /// A tone lights the column of its own pitch, twice as quiet is lower, and
    /// silence is dark.
    void spectrumKnowsPitchFromPitch()
    {
        Spectrum spectrum(64);
        std::vector<float> sound(Spectrum::kFrames, 0.0f);
        for (const float level : spectrum.of(sound.data())) {
            QCOMPARE(level, 0.0f);
        }
        float before = 0;
        for (const double pitch : {60.0, 110.0, 440.0, 1000.0, 5200.0, 12000.0}) {
            for (const double loud : {0.5, 0.05}) {
                for (size_t i = 0; i < sound.size(); ++i) {
                    sound[i] = float(loud * std::sin(2 * M_PI * pitch * double(i) / kSampleRate));
                }
                const std::vector<float> &levels = spectrum.of(sound.data());
                const auto top = std::max_element(levels.begin(), levels.end());
                const double shown = spectrum.pitchOf(int(top - levels.begin()));
                QVERIFY2(shown > pitch / 1.2 && shown < pitch * 1.2, qPrintable(QStringLiteral("%1 for %2").arg(shown).arg(pitch)));
                QVERIFY(loud > 0.1 || *top < before);
                before = *top;
            }
        }
        QVERIFY(spectrum.pitchOf(0) < 60 && spectrum.pitchOf(63) > 10000);
    }

    /// The start is remembered as a number in the list of marks, and a new
    /// mark placed before it quietly took its number.
    void newMarkDoesNotMoveTheStart()
    {
        Sound sound;
        sound.addCuePoint({QStringLiteral("chorus"), 5000});
        sound.setDefaultCue(0);
        sound.addCuePoint({QStringLiteral("intro"), 1000});
        QCOMPARE(sound.startPositionMs(), 5000);
        sound.moveCuePoint(1, 200); // dragged past the other one
        sound.sortCuePoints();
        QCOMPARE(sound.startPositionMs(), 200);
        QCOMPARE(sound.cuePoints().first().name, QStringLiteral("chorus"));
    }

    void rootFolderCanStandAnywhere()
    {
        QTemporaryDir dir;
        QDir(dir.path()).mkdir("Memes");
        QDir(dir.path()).mkdir("Music");
        SoundLibrary library;
        library.setRootPath(dir.path());
        const QString root = SoundLibrary::rootCategoryLabel();
        QCOMPARE(library.categories(), (QStringList{root, "Memes", "Music"}));
        // Saved by a version in which the main folder could not be moved.
        library.setCategoryOrder({"Music", "Memes"});
        QCOMPARE(library.categories(), (QStringList{root, "Music", "Memes"}));
        library.setCategoryOrder({"Music", SoundLibrary::rootToken(), "Memes"});
        QCOMPARE(library.categories(), (QStringList{"Music", root, "Memes"}));
        // One that appears later is not hidden behind an order made without it.
        QDir(dir.path()).mkdir("New");
        library.rescan();
        QCOMPARE(library.categories(), (QStringList{"Music", root, "Memes", "New"}));
    }

    void deletedSoundComesBackAsItWas()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("one.wav");
        writeWav(path, 300);
        SoundLibrary library;
        library.setRootPath(dir.path());
        library.find(path)->setGain(0.25f);
        library.find(path)->addCuePoint({QStringLiteral("drop"), 100});

        const QString trashed = library.moveToTrash(library.indexOfPath(path));
        if (trashed.isEmpty() && !haveSound()) {
            QSKIP("there is no trash here; tests/with-private-pipewire.sh makes one");
        }
        QVERIFY(!trashed.isEmpty());
        QVERIFY(!QFile::exists(path));
        QVERIFY(!library.find(path));
        QVERIFY(library.putBack(trashed, path));
        QVERIFY(QFile::exists(path));
        QCOMPARE(library.find(path)->gain(), 0.25f);
        QCOMPARE(library.find(path)->cuePoints().size(), 1);
    }

    /// A new sound is brought to the volume of the others, but a folder full of
    /// sounds that has just been opened is not full of new sounds.
    void onlyAdditionsAreNewcomers()
    {
        QTemporaryDir dir;
        writeWav(dir.filePath("a.wav"), 50);
        writeWav(dir.filePath("b.wav"), 50);
        {
            SoundLibrary library;
            library.setRootPath(dir.path());
            QVERIFY(library.takeNewcomers().isEmpty());
        }
        writeWav(dir.filePath("c.wav"), 50); // while the program is closed
        SoundLibrary library;
        library.setRootPath(dir.path());
        QCOMPARE(library.takeNewcomers(), QStringList{dir.filePath("c.wav")});
        writeWav(dir.filePath("d.wav"), 50); // and while it is running
        library.rescan();
        QCOMPARE(library.takeNewcomers(), QStringList{dir.filePath("d.wav")});
    }

    static QStringList standing(const SoundLibrary &library, const QString &category = {})
    {
        QStringList names;
        for (const Sound &sound : library.sounds()) {
            if (sound.category() == category) {
                names << sound.title();
            }
        }
        return names;
    }

    /// A folder opened for the first time stands by the alphabet. What comes later goes
    /// to the end, one after another. It used to get in among those nobody had moved by
    /// hand, by the alphabet again, and it looked like no order at all.
    void newSoundsGoToTheEnd()
    {
        QTemporaryDir dir;
        QDir(dir.path()).mkdir("Whole");
        const auto bring = [&dir](std::initializer_list<const char *> names) {
            for (const char *name : names) {
                writeWav(dir.filePath(QLatin1String(name)) + ".wav", 50);
            }
        };
        const auto paths = [&dir](const QStringList &names) {
            QStringList all;
            for (const QString &name : names) {
                all << dir.filePath(name + ".wav");
            }
            return all;
        };
        bring({"d", "b", "f"});
        {
            SoundLibrary library;
            library.setRootPath(dir.path());
            QCOMPARE(standing(library), (QStringList{"b", "d", "f"}));
            bring({"c"});
            library.rescan();
            QCOMPARE(standing(library), (QStringList{"b", "d", "f", "c"}));
            bring({"a"});
            library.rescan();
            QCOMPARE(standing(library), (QStringList{"b", "d", "f", "c", "a"}));
            library.rescan();
            QCOMPARE(standing(library), (QStringList{"b", "d", "f", "c", "a"}));
            // It is kept without waiting for the program to be closed.
            QTest::qWait(700);
            {
                SoundLibrary next;
                next.setRootPath(dir.path());
                QCOMPARE(standing(next), (QStringList{"b", "d", "f", "c", "a"}));
            }
            library.reorderCategory({}, paths({"f", "a", "b", "d", "c"}));
            QVERIFY(QFile::remove(dir.filePath("d.wav"))); // it will be taken back
            library.rescan();
            bring({"e"});
            library.rescan();
            QCOMPARE(standing(library), (QStringList{"f", "a", "b", "c", "e"}));
            bring({"d"});
            library.rescan();
            QCOMPARE(standing(library), (QStringList{"f", "a", "b", "d", "c", "e"}));
            bring({"h", "g"}); // at once: neither is the later one
            library.rescan();
            QCOMPARE(standing(library), (QStringList{"f", "a", "b", "d", "c", "e", "g", "h"}));
            bring({"Whole/z", "Whole/y"}); // and here there was nobody to go after
            library.rescan();
            QCOMPARE(standing(library, "Whole"), (QStringList{"y", "z"}));
            // Nobody has arranged it: it goes on by the alphabet.
            QVERIFY(library.renameSound(library.indexOfPath(dir.filePath("Whole/y.wav")), "zz"));
            QCOMPARE(standing(library, "Whole"), (QStringList{"z", "zz"}));
        }
        bring({"0"}); // while the program is closed
        SoundLibrary library;
        library.setRootPath(dir.path());
        QCOMPARE(standing(library), (QStringList{"f", "a", "b", "d", "c", "e", "g", "h", "0"}));
        QCOMPARE(standing(library, "Whole"), (QStringList{"z", "zz"}));
    }

    /// As earlier versions have left it: some were moved by hand, the rest never. The new
    /// one goes after both.
    void newSoundGoesAfterThoseNeverMoved()
    {
        QTemporaryDir dir;
        for (const char *name : {"a.wav", "b.wav", "c.wav", "d.wav"}) {
            writeWav(dir.filePath(QLatin1String(name)), 50);
        }
        SoundLibrary library;
        library.setRootPath(dir.path());
        library.find(dir.filePath("d.wav"))->setOrder(0);
        library.find(dir.filePath("b.wav"))->setOrder(1);
        library.rescan();
        QCOMPARE(standing(library), (QStringList{"d", "b", "a", "c"}));
        writeWav(dir.filePath("aa.wav"), 50);
        library.rescan();
        QCOMPARE(standing(library), (QStringList{"d", "b", "a", "c", "aa"}));
        library.rescan();
        QCOMPARE(standing(library), (QStringList{"d", "b", "a", "c", "aa"}));
    }

    /// A sound that has been here before is remembered, and its volume should be. Its
    /// place should not: brought again, it turned up in the middle.
    void soundBroughtAgainGoesToTheEnd()
    {
        QTemporaryDir dir;
        QTemporaryDir from;
        QDir(dir.path()).mkdir("Memes");
        for (const char *name : {"a.wav", "b.wav", "c.wav", "Memes/k.wav"}) {
            writeWav(dir.filePath(QLatin1String(name)), 50);
        }
        writeWav(from.filePath("a.wav"), 50);
        SoundLibrary library;
        library.setRootPath(dir.path());
        const QString a = dir.filePath("a.wav");
        library.reorderCategory({}, {a, dir.filePath("b.wav"), dir.filePath("c.wav")});
        library.find(a)->setGain(0.25f);
        library.rescan();
        QVERIFY(QFile::remove(a));
        library.rescan();
        QCOMPARE(standing(library), (QStringList{"b", "c"}));

        // Back by itself, as from a disk that was not plugged in: nothing has changed.
        writeWav(a, 50);
        library.rescan();
        QCOMPARE(standing(library), (QStringList{"a", "b", "c"}));

        QVERIFY(QFile::remove(a));
        library.rescan();
        QCOMPARE(library.importFiles({from.filePath("a.wav")}, {}), QStringList{a});
        QCOMPARE(standing(library), (QStringList{"b", "c", "a"}));
        QCOMPARE(library.find(a)->gain(), 0.25f);

        // Into another category it goes the same way.
        QVERIFY(library.moveToCategory(library.indexOfPath(dir.filePath("c.wav")), "Memes"));
        QVERIFY(library.moveToCategory(library.indexOfPath(dir.filePath("b.wav")), "Memes"));
        QCOMPARE(standing(library), QStringList{"a"});
        QCOMPARE(standing(library, "Memes"), (QStringList{"k", "c", "b"}));

        // Nobody is left there to go after, and the old number must not put one of
        // those who have come together before the other.
        for (const char *name : {"Memes/k.wav", "Memes/c.wav", "Memes/b.wav"}) {
            QVERIFY(QFile::remove(dir.filePath(QLatin1String(name))));
        }
        library.rescan();
        writeWav(from.filePath("k.wav"), 50);
        QCOMPARE(library.importFiles({from.filePath("k.wav"), from.filePath("a.wav")}, "Memes").size(), 2);
        QCOMPARE(standing(library, "Memes"), (QStringList{"a", "k"}));
        library.rescan();
        QCOMPARE(standing(library, "Memes"), (QStringList{"a", "k"}));
    }

    /// Kept is what somebody holds, and of the rest as much as there is room for:
    /// the long ones go first, those with keys last.
    void unusedRecordingsMakeRoom()
    {
        QTemporaryDir dir;
        const auto make = [&dir](const char *name, int ms) {
            const QString path = dir.filePath(QLatin1String(name));
            writeWav(path, ms);
            return path.toStdString();
        };
        const std::string songs[] = {make("song 0.wav", 5000), make("song 1.wav", 5000), make("song 2.wav", 5000)};
        const std::string keyed = make("keyed.wav", 300);
        const std::string shorts[] = {make("0.wav", 300), make("1.wav", 300), make("2.wav", 300)};

        DecodeManager decoder(3u << 20); // two songs and a little more
        std::map<std::string, std::weak_ptr<AudioData>> seen;
        const auto hear = [&](const std::string &file) {
            const AudioDataPtr data = decoder.acquire(file);
            seen[file] = data;
            QTRY_VERIFY(data->isComplete());
            QVERIFY(!data->isFailed());
        };
        const auto isKept = [&seen](const std::string &file) { return !seen[file].expired(); };

        decoder.preload(keyed);
        hear(keyed);
        for (const std::string &file : shorts) {
            hear(file);
        }
        // Held: played, or shown in the timeline. It is not reckoned with, and it
        // is not decoded again beside itself.
        AudioDataPtr held = decoder.acquire(songs[0]);
        QTRY_VERIFY(held->isComplete());
        seen[songs[0]] = held;
        hear(songs[1]);
        decoder.trim();
        hear(songs[2]);
        decoder.trim();
        QTRY_VERIFY(!isKept(songs[1])); // the one longest untouched of the long ones
        QCOMPARE(decoder.acquire(songs[0]), held);
        for (const std::string &file : shorts) {
            QVERIFY(isKept(file));
        }
        // Let go of, it is one of many.
        held.reset();
        hear(songs[2]);
        decoder.trim();
        QTRY_VERIFY(!isKept(songs[0]));
        QVERIFY(isKept(songs[2]));

        decoder.setBudget(600u << 10); // for one short one
        QTRY_VERIFY(!isKept(shorts[0]) && !isKept(shorts[2]) && !isKept(songs[2]));
        QVERIFY(isKept(keyed));
    }

    /// Going through a list of mixes used to decode every one of them to its end,
    /// 700 MB each, for nobody.
    void passedByIsNotDecoded()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("mix.wav");
        writeWav(path, 60000);
        DecodeManager decoder;
        const std::weak_ptr<AudioData> passed = decoder.acquire(path.toStdString());
        decoder.trim();
        QCOMPARE(decoder.usedBytes(), 0u);
        QTRY_VERIFY(passed.expired());

        // One with a key is wanted though nobody holds it yet.
        decoder.preload(path.toStdString());
        decoder.trim();
        const AudioDataPtr wanted = decoder.acquire(path.toStdString());
        QTRY_VERIFY(wanted->isComplete());
        QCOMPARE(wanted->durationMs(), 60000);
    }

    void oneKeyDoesOneThing()
    {
        Settings settings;
        settings.setHotkeyBindings({{"stop-all", "82"}, {"sound:/a", "79"}});
        QCOMPARE(settings.bindKey("sound:/b", "79"), QStringLiteral("sound:/a"));
        QCOMPARE(settings.hotkeyBindings(),
                 (QHash<QString, QString>{{"stop-all", "82"}, {"sound:/b", "79"}}));
        QVERIFY(settings.bindKey("sound:/b", {}).isEmpty());
        QCOMPARE(settings.hotkeyBindings().size(), 1);
    }

    /// Every write waits for the disk, and the window with it. A slider used to
    /// make a hundred of them.
    void settingsAreWrittenOnceTheHandStops()
    {
        const QString file = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
                           + QStringLiteral("/pipecastrc");
        const auto onDisk = [&file] {
            return KConfigGroup(KSharedConfig::openConfig(file, KConfig::SimpleConfig,
                                                          QStandardPaths::AppDataLocation), "General")
                .readEntry("MicVolume", -1.0);
        };
        QTest::qWait(400); // whatever the tests before this one have left
        QFile::remove(file);
        {
            Settings settings;
            for (int i = 1; i <= 50; ++i) {
                settings.setMicVolume(float(i) / 100);
            }
            QVERIFY(!QFile::exists(file));
            QCOMPARE(settings.micVolume(), 0.5f); // while the program knows it at once
            QTRY_VERIFY(QFile::exists(file));
            settings.setMicVolume(0.75f);
        }
        QCOMPARE(onDisk(), 0.75); // the end of the program does not lose the last change
    }

    void searchUnderstandsTheOtherLayout_data()
    {
        QTest::addColumn<QString>("name");
        QTest::addColumn<QString>("query");
        QTest::addColumn<bool>("found");
        QTest::newRow("as typed")       << "Vine boom" << "vine" << true;
        QTest::newRow("latin as cyrillic") << "Vine boom" << QStringLiteral("мшту") << true;
        QTest::newRow("cyrillic as latin") << QStringLiteral("Тарзан") << "nfhp" << true;
        QTest::newRow("the letter yo")  << QStringLiteral("Орёт") << QStringLiteral("орет") << true;
        QTest::newRow("case")           << QStringLiteral("ТАРЗАН") << QStringLiteral("тар") << true;
        QTest::newRow("something else") << "Vine boom" << "siren" << false;
        QTest::newRow("nothing typed")  << "Vine boom" << "  " << true;
    }
    void searchUnderstandsTheOtherLayout()
    {
        QFETCH(QString, name);
        QFETCH(QString, query);
        QFETCH(bool, found);
        QCOMPARE(nameMatches(name, query), found);
    }

    // --- how loud and how it looks -----------------------------------------

    /// A tone of 997 Hz in both channels is as loud as its level says: that is
    /// how the standard is calibrated.
    void loudnessFollowsTheStandard_data()
    {
        QTest::addColumn<double>("amplitude");
        QTest::addColumn<int>("ms");
        QTest::addColumn<double>("expected");
        QTest::newRow("-20 dB, 3 s")            << 0.1 << 3000 << -20.0;
        QTest::newRow("-6 dB, 3 s")             << 0.5 << 3000 << -6.02;
        QTest::newRow("shorter than a block")   << 0.1 << 200  << -20.0;
    }
    void loudnessFollowsTheStandard()
    {
        QFETCH(double, amplitude);
        QFETCH(int, ms);
        QFETCH(double, expected);
        std::vector<int16_t> samples;
        for (int i = 0; i < kSampleRate / 1000 * ms; ++i) {
            const auto s = int16_t(amplitude * 32767 * std::sin(2 * M_PI * 997 * i / kSampleRate));
            samples.push_back(s);
            samples.push_back(s);
        }
        LoudnessMeter meter;
        meter.add(samples.data(), int(samples.size() / 2));
        QVERIFY2(std::abs(meter.lufs() - expected) < 0.3, qPrintable(QString::number(meter.lufs())));
    }

    void silenceDoesNotMakeASoundQuieter()
    {
        std::vector<int16_t> samples;
        for (int i = 0; i < kSampleRate * 6; ++i) {
            const auto s = i < kSampleRate * 2
                ? int16_t(3277 * std::sin(2 * M_PI * 997 * i / kSampleRate)) : int16_t(0);
            samples.push_back(s);
            samples.push_back(s);
        }
        LoudnessMeter meter;
        meter.add(samples.data(), int(samples.size() / 2));
        QVERIFY2(std::abs(meter.lufs() + 20) < 0.8, qPrintable(QString::number(meter.lufs())));
    }

    void portraitIsMadeOncePerFile()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("half.wav");
        // Loud, then nothing: the picture has to show exactly that.
        writeWav(path, 1000, [](double t) { return t < 0.5 ? 0.8 * std::sin(2 * M_PI * 440 * t) : 0.0; });

        WaveCache first;
        QSignalSpy made(&first, &WaveCache::ready);
        QVERIFY(!first.get(path));
        QTRY_COMPARE(made.size(), 1);
        const WaveThumbPtr wave = first.get(path);
        QVERIFY(wave);
        QCOMPARE(wave->durationMs, 1000);
        QVERIFY(wave->level[40] > 120);
        QVERIFY(wave->level[150] < 5);

        // Another start of the program reads it back without decoding.
        WaveCache second;
        const WaveThumbPtr again = second.get(path);
        QVERIFY(again);
        QCOMPARE(again->level, wave->level);

        // Another file under the same name is another sound.
        QTest::qWait(20);
        writeWav(path, 700);
        QSignalSpy remade(&second, &WaveCache::ready);
        QVERIFY(!second.get(path));
        QTRY_COMPARE(remade.size(), 1);
        QCOMPARE(second.get(path)->durationMs, 700);
    }

    // --- the catalog -------------------------------------------------------

    void pagesAreReadCarefully()
    {
        const QUrl from(QStringLiteral("https://www.example.org/en/search/?name=x"));
        const auto one = [&](const QString &inside) {
            return SoundCatalog::parse(QStringLiteral("<p><div class=\"instant\">%1</div><div class=\"instant\">"
                "<a href=\"/en/instant/z-1/\" class=\"instant-link\">Z</a><b onclick=\"play('/z.mp3')\"></b></div>")
                .arg(inside), from);
        };
        const QList<SoundCatalog::Entry> good = one(QStringLiteral(
            "<div style=\"background-color:#ABCDEF;\"></div><button onclick=\"play('/media/sounds/a&amp;b.mp3', 'l')\">"
            "</button><a href=\"/en/instant/a-b-7/\" class=\"instant-link x\">\n A &amp;lt; &quot;B&quot; &#1046;&#x27; </a>"));
        QCOMPARE(good.size(), 2);
        QCOMPARE(good.first().name, QStringLiteral("A &lt; \"B\" Ж'"));
        QCOMPARE(good.first().soundUrl, QStringLiteral("https://www.example.org/media/sounds/a&b.mp3"));
        QCOMPARE(good.first().color, QStringLiteral("ABCDEF"));
        QCOMPARE(good.first().slug, QStringLiteral("a-b-7"));
        // What cannot be played or named is left out, and does not take its
        // neighbour's sound or name.
        const QString link = QStringLiteral("<a href=\"/en/instant/q/\" class=\"instant-link\">Q</a>");
        for (const QString &bad : {link, QStringLiteral("<b onclick=\"play('/q.mp3')\"></b>"),
                 link + QStringLiteral("<b onclick=\"play('javascript:alert(1)')\"></b>"),
                 link + QStringLiteral("<b onclick=\"play('file:///etc/passwd')\"></b>"), QString()}) {
            const QList<SoundCatalog::Entry> rest = one(bad);
            QCOMPARE(rest.size(), 1);
            QCOMPARE(rest.first().name, QStringLiteral("Z"));
        }
        QVERIFY(SoundCatalog::parse(QStringLiteral("<html>something else</html>"), from).isEmpty());
    }

    void titlesBecomeUsableFileNames_data()
    {
        QTest::addColumn<QString>("title");
        QTest::addColumn<QString>("file");
        QTest::newRow("plain")   << "Vine boom" << "Vine boom.mp3";
        QTest::newRow("paths")   << "../../etc/passwd" << "_.._etc_passwd.mp3";
        QTest::newRow("hidden")  << ".bashrc" << "bashrc.mp3";
        QTest::newRow("control") << QStringLiteral("a\u0007b\nc") << "ab c.mp3";
        QTest::newRow("empty")   << "   " << "sound.mp3";
        QTest::newRow("cyrillic") << QStringLiteral("Кот: орёт?") << QStringLiteral("Кот_ орёт_.mp3");
    }
    void titlesBecomeUsableFileNames()
    {
        QFETCH(QString, title);
        QFETCH(QString, file);
        QCOMPARE(SoundCatalog::fileNameFor(title, QStringLiteral("https://x/y.mp3")), file);
    }

    // --- starting twice, and updates ---------------------------------------

    void secondStartAsksForTheWindow()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("s"));
        QVERIFY(!SingleInstance::askToShow(path));

        SingleInstance first;
        QSignalSpy asked(&first, &SingleInstance::showRequested);
        first.listen(path);
        bool answered = false;
        std::unique_ptr<QThread> second(QThread::create([&] {
            answered = SingleInstance::askToShow(path);
        }));
        second->start();
        QTRY_VERIFY(second->isFinished());
        QVERIFY(answered);
        QCOMPARE(asked.size(), 1);
    }

    void versionsAreComparedAsNumbers()
    {
        QVERIFY(UpdateChecker::isNewer(QStringLiteral("1.10.0"), QStringLiteral("1.9.3")));
        QVERIFY(!UpdateChecker::isNewer(QStringLiteral("1.9.3"), QStringLiteral("1.10.0")));
        QVERIFY(!UpdateChecker::isNewer(QStringLiteral("1.0.0"), QStringLiteral("1.0.0")));
    }

    void updateCheckUnderstandsTheAnswer_data()
    {
        QTest::addColumn<QByteArray>("answer");
        QTest::addColumn<QString>("expected");
        auto json = [](const char *tag) {
            return QByteArray("200 OK|{\"tag_name\":\"") + tag + "\"}";
        };
        QTest::newRow("newer")        << json("v99.0.0") << "available 99.0.0";
        QTest::newRow("same") << json(PIPECAST_VERSION) << "latest";
        QTest::newRow("older")        << json("v0.0.1") << "latest";
        QTest::newRow("no releases")  << QByteArray("404 Not Found|{}") << "none";
        QTest::newRow("server error") << QByteArray("500 Oops|{}") << "failed";
        QTest::newRow("nonsense")     << QByteArray("200 OK|<html>") << "failed";
    }
    void updateCheckUnderstandsTheAnswer()
    {
        QFETCH(QByteArray, answer);
        QFETCH(QString, expected);
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        connect(&server, &QTcpServer::newConnection, &server, [&] {
            QTcpSocket *socket = server.nextPendingConnection();
            connect(socket, &QTcpSocket::readyRead, socket, [socket, answer] {
                const QByteArray body = answer.mid(answer.indexOf('|') + 1);
                socket->write("HTTP/1.1 " + answer.left(answer.indexOf('|'))
                              + "\r\nConnection: close\r\nContent-Length: "
                              + QByteArray::number(body.size()) + "\r\n\r\n" + body);
                socket->disconnectFromHost();
            });
        });

        UpdateChecker checker;
        checker.setEndpoint(QUrl(QStringLiteral("http://127.0.0.1:%1/").arg(server.serverPort())));
        QString got;
        connect(&checker, &UpdateChecker::updateAvailable, this,
                [&](const QString &v) { got = QStringLiteral("available ") + v; });
        connect(&checker, &UpdateChecker::upToDate, this, [&] { got = QStringLiteral("latest"); });
        connect(&checker, &UpdateChecker::noReleases, this, [&] { got = QStringLiteral("none"); });
        connect(&checker, &UpdateChecker::failed, this, [&] { got = QStringLiteral("failed"); });
        checker.check();
        QTRY_VERIFY(!got.isEmpty());
        QCOMPARE(got, expected);
    }

    // --- a newer version ---------------------------------------------------

    void onlyAnInstalledCopyIsReplaced()
    {
        using Kind = Updater::Kind;
        const bool arch = !QStandardPaths::findExecutable(QStringLiteral("pacman")).isEmpty();
        QCOMPARE(Updater::kindOf(QStringLiteral("/usr/bin/pipecast")), arch ? Kind::Package : Kind::Unknown);
        QCOMPARE(Updater::kindOf(QStringLiteral("/usr/local/bin/pipecast")), Kind::Unknown);
        QTemporaryDir dir;
        QDir(dir.path()).mkpath(QStringLiteral("bin"));
        QDir(dir.path()).mkpath(QStringLiteral("build"));
        QCOMPARE(Updater::kindOf(dir.filePath(QStringLiteral("bin/pipecast"))), Kind::Unknown);
        QDir(dir.path()).mkpath(QStringLiteral("share/pipecast/scripts"));
        QVERIFY(QFile(dir.filePath(QStringLiteral("share/pipecast/scripts/install-virtual-mic.sh"))).open(QIODevice::WriteOnly));
        QCOMPARE(Updater::kindOf(dir.filePath(QStringLiteral("bin/pipecast"))), Kind::Own);
        QCOMPARE(Updater::kindOf(dir.filePath(QStringLiteral("build/pipecast"))), Kind::Unknown);
    }

    static QString textOf(const QString &path)
    {
        QFile file(path);
        return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()) : QString();
    }

    void updateGoesThroughItsStages()
    {
        FakeRelease release("echo \"$*\" > \"$2/told\"\n"
                            "echo ::prepare; echo ::build 10; echo noise; echo ::build 60\n"
                            "echo ::a word nobody knows; echo ':: install something'; echo ::install; echo new > \"$2/bin/pipecast\"\n");
        Updater updater(release.program());
        QStringList seen;
        connect(&updater, &Updater::changed, this, [&] {
            seen << QStringLiteral("%1:%2").arg(int(updater.stage())).arg(updater.percent());
        });
        updater.start(QStringLiteral("v99.0")); // not a number
        QCOMPARE(updater.stage(), Updater::Stage::Resting);
        updater.start(QStringLiteral("99.0.0"));
        QVERIFY(updater.isBusy());
        QTRY_COMPARE(updater.stage(), Updater::Stage::Done);
        QVERIFY(updater.trouble().isEmpty());
        seen.removeDuplicates();
        QCOMPARE(seen, QStringList({"1:0", "2:0", "3:10", "3:60", "5:60", "6:60"}));

        // It is told where, which and out of what; it has put the new one there.
        const QStringList told = textOf(release.home() + QStringLiteral("/told")).trimmed().split(QLatin1Char(' '));
        QCOMPARE(told.mid(0, 4), QStringList({"--own", release.home(), "--version", "99.0.0"}));
        QCOMPARE(told.value(4), QStringLiteral("--archive"));
        QCOMPARE(textOf(release.program()), QStringLiteral("new\n"));
        // The log is for people, and nothing else is left behind.
        QCOMPARE(textOf(Updater::logPath()), QStringLiteral("noise\n:: install something\n"));
        const QDir left = QFileInfo(Updater::logPath()).dir();
        QTRY_COMPARE(left.entryList(QDir::NoDotAndDotDot | QDir::AllEntries), QStringList{"log.txt"});
    }

    void failedUpdateTellsWhy_data()
    {
        QTest::addColumn<QByteArray>("script");
        QTest::addColumn<int>("status");
        QTest::addColumn<QString>("trouble");
        QTest::newRow("not there")  << QByteArray("exit 0") << 404 << "could not be fetched";
        QTest::newRow("tools")      << QByteArray("echo ::missing cmake ninja; exit 1") << 200 << "cmake, ninja";
        QTest::newRow("compiler")   << QByteArray("echo ::build 40; exit 2") << 200 << "could not be built";
        QTest::newRow("no script")  << QByteArray() << 200 << "";
        QTest::newRow("password")   << QByteArray("echo ::password; echo ::refused; exit 126") << 200 << "Without the password";
        QTest::newRow("no room")    << QByteArray("echo ::install; exit 1") << 200 << "could not be put in its place";
    }
    void failedUpdateTellsWhy()
    {
        QFETCH(QByteArray, script);
        QFETCH(int, status);
        QFETCH(QString, trouble);
        FakeRelease release(script);
        release.status = status;
        Updater updater(release.program());
        updater.start(QStringLiteral("99.0.0"));
        QTRY_VERIFY(!updater.isBusy());
        if (trouble.isEmpty()) { // an empty script does nothing, and that well
            QCOMPARE(updater.stage(), Updater::Stage::Done);
            return;
        }
        QCOMPARE(updater.stage(), Updater::Stage::Failed);
        QVERIFY2(updater.trouble().contains(trouble), qPrintable(updater.trouble()));
        QVERIFY(QFile::exists(Updater::logPath()));
        QCOMPARE(textOf(release.program()), QString()); // the old one is as it was
        // Tried again, it goes on from where it stopped.
        release.status = 200;
        updater.start(QStringLiteral("99.0.0"));
        QTRY_VERIFY(!updater.isBusy());
        QCOMPARE(release.asked.size(), status == 200 ? 1 : 2);
    }

    void brokenArchiveIsNoVersion()
    {
        FakeRelease release("exit 0");
        release.archive = "<html>try again later</html>";
        Updater updater(release.program());
        updater.start(QStringLiteral("99.0.0"));
        QTRY_COMPARE(updater.stage(), Updater::Stage::Failed);
        QVERIFY2(updater.trouble().contains(QStringLiteral("could not be unpacked")), qPrintable(updater.trouble()));
    }

    /// What an old version says to the script of this one, and what it hears. The
    /// script is the real one, only the work is done by somebody else.
    void ownScriptKeepsTheBargain()
    {
        const QByteArray script = textOf(QStringLiteral(PIPECAST_SOURCE "/scripts/update.sh")).toUtf8();
        QVERIFY(!script.isEmpty());
        FakeRelease release(script);
        release.add(QStringLiteral("scripts/install.sh"),
                    "#!/bin/bash\n[ \"$JOBS\" -ge 1 ] || exit 9\necho '[ 57%] Building'\n"
                    "[ -e \"$PREFIX/ready\" ] || { touch \"$PREFIX/ready\"\n"
                    "echo '  Could not find a package configuration file provided by \"Qt6Svg\" with any of' >&2\nexit 1; }\n"
                    "echo '==> Installing into there'\necho new > \"$PREFIX/bin/pipecast\"\n");
        Updater updater(release.program());
        QStringList seen;
        connect(&updater, &Updater::changed, this, [&] {
            seen << QStringLiteral("%1:%2").arg(int(updater.stage())).arg(updater.percent());
        });
        updater.start(QStringLiteral("99.0.0"));
        QTRY_COMPARE(updater.stage(), Updater::Stage::Failed);
        QCOMPARE(updater.trouble(), QStringLiteral("These are missing for the build: Qt6Svg"));
        seen.clear();
        updater.start(QStringLiteral("99.0.0"));
        QTRY_COMPARE(updater.stage(), Updater::Stage::Done);
        seen.removeDuplicates();
        QCOMPARE(seen, QStringList({"2:0", "3:57", "5:57", "6:57"}));
        QCOMPARE(textOf(release.program()), QStringLiteral("new\n"));
    }

    void packageIsHandedToPacman()
    {
        FakeRelease release(textOf(QStringLiteral(PIPECAST_SOURCE "/scripts/update.sh")).toUtf8());
        release.add(QStringLiteral("packaging/aur/pipecast/PKGBUILD"),
                    textOf(QStringLiteral(PIPECAST_SOURCE "/packaging/aur/pipecast/PKGBUILD")).toUtf8());
        // Nothing of the system is touched: these three stand in for it.
        const QString tools = release.dir.filePath(QStringLiteral("tools"));
        const QByteArray at = tools.toUtf8();
        FakeRelease::put(tools + QStringLiteral("/pacman"), "#!/bin/bash\n[ \"$1\" = -T ] && { echo ninja; exit 127; }\nexit 1\n");
        FakeRelease::put(tools + QStringLiteral("/makepkg"),
                         "#!/bin/bash\nfile=\"$PKGDEST/pipecast-99.0.0-1-any.pkg.tar.zst\"\n"
                         "[ \"$1\" = --packagelist ] && { echo \"$file\"; exit; }\n"
                         "grep -q '^pkgver=99.0.0' PKGBUILD && [ -s pipecast-99.0.0.tar.gz ] || exit 5\n"
                         "echo built >> " + at + "/built; echo '[3/4] Building'; touch \"$file\"\n");
        FakeRelease::put(tools + QStringLiteral("/pkexec"),
                         "#!/bin/bash\necho \"$*\" >> " + at + "/asked\n"
                         "[ \"$2\" = -U ] && [ ! -e " + at + "/given ] && { touch " + at + "/given; exit 126; }\n"
                         "echo loading packages...\n");
        const QByteArray path = qgetenv("PATH");
        const auto restore = qScopeGuard([&path] { qputenv("PATH", path); });
        qputenv("PATH", at + ":" + path);

        Updater updater(QStringLiteral("/usr/bin/pipecast"));
        QCOMPARE(updater.kind(), Updater::Kind::Package);
        QStringList seen;
        connect(&updater, &Updater::changed, this, [&] {
            seen << QStringLiteral("%1:%2:%3").arg(int(updater.stage())).arg(updater.percent()).arg(updater.wanted());
        });
        updater.start(QStringLiteral("99.0.0"));
        QTRY_VERIFY(!updater.isBusy());
        QCOMPARE(updater.trouble(), QStringLiteral("Without the password nothing has been changed"));
        // The tools for the build first, and the second password for the program.
        QVERIFY2(seen.contains(QStringLiteral("4:0:ninja")) && seen.contains(QStringLiteral("3:75:ninja"))
                 && seen.contains(QStringLiteral("4:75:")), qPrintable(seen.join(QLatin1Char(' '))));
        // It is not built again for the sake of a password.
        updater.start(QStringLiteral("99.0.0"));
        QTRY_VERIFY(!updater.isBusy());
        QCOMPARE(updater.stage(), Updater::Stage::Done);
        QCOMPARE(textOf(tools + QStringLiteral("/built")), QStringLiteral("built\n"));
        const QStringList asked = textOf(tools + QStringLiteral("/asked")).trimmed().split(QLatin1Char('\n'));
        QCOMPARE(asked.size(), 4);
        QCOMPARE(asked.first(), QStringLiteral("pacman -S --needed --noconfirm --asdeps ninja"));
        QVERIFY(asked.last().startsWith(QStringLiteral("pacman -U --noconfirm --ask 4 /")));
        QVERIFY(asked.last().endsWith(QStringLiteral("/pipecast-99.0.0-1-any.pkg.tar.zst")));
    }

    /// A build is a crowd of processes, and all of them have to go.
    void updateCanBeCalledOff()
    {
        FakeRelease release("sleep 60 & echo $! > \"$2/child\"; echo ::build 5; wait\n");
        const QString child = release.home() + QStringLiteral("/child");
        const auto lives = [&child] { return QFile::exists(QStringLiteral("/proc/") + textOf(child).trimmed()); };
        {
            Updater updater(release.program());
            updater.start(QStringLiteral("99.0.0"));
            QTRY_COMPARE(updater.stage(), Updater::Stage::Building);
            QVERIFY(lives());
            updater.cancel();
            QCOMPARE(updater.stage(), Updater::Stage::Resting);
            QTRY_VERIFY(!lives());
            // At once and from the beginning.
            updater.start(QStringLiteral("99.0.0"));
            QTRY_COMPARE(updater.stage(), Updater::Stage::Building);
            QCOMPARE(release.asked.size(), 2);
            QVERIFY(lives());
        }
        QTRY_VERIFY(!lives()); // nor does it go on without the program
    }

    /// The first steps are for whoever has never seen the program. Those who had it
    /// before there were any are left alone, and whoever is interrupted in the
    /// middle of them is not taken for somebody who has been through.
    void newcomerIsKnownByNoSettings()
    {
        const QString dir = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
        const QString file = dir + QStringLiteral("/pipecastrc");
        // Plasma puts its own settings into those of every program, and into the
        // very group ours are in. Nobody was ever new to it.
        const QString globals = dir + QStringLiteral("/kdeglobals");
        QTest::qWait(400); // whatever the tests before this one have left to be written
        const QString keep[] = {file + QStringLiteral(".keep"), globals + QStringLiteral(".keep")};
        QFile::rename(file, keep[0]);
        QFile::rename(globals, keep[1]);
        const auto restore = qScopeGuard([&] {
            QFile::remove(file);
            QFile::remove(globals);
            QFile::rename(keep[0], file);
            QFile::rename(keep[1], globals);
        });
        FakeRelease::put(globals, "[General]\nColorScheme=BreezeDark\nfont=Noto Sans,10\n");
        {
            Settings settings;
            QVERIFY(!KConfigGroup(KSharedConfig::openConfig(QStringLiteral("pipecastrc")), QStringLiteral("General")).keyList().isEmpty());
            QVERIFY(!settings.isWelcomed());
            settings.setWelcomed(false); // it has begun
            settings.setTheme(QStringLiteral("mint"));
        }
        QVERIFY(QFile::exists(file));
        {
            Settings settings;
            QVERIFY(!settings.isWelcomed()); // and was interrupted
            settings.setWelcomed(true);
        }
        QVERIFY(Settings().isWelcomed());
        FakeRelease::put(file, "[General]\nTheme=mint\n"); // as every version before this one left it
        QVERIFY(Settings().isWelcomed());
    }

    /// The bridge waits thirteen seconds at the start of a session, for the sake of
    /// EasyEffects. Somebody who has just pressed the button does not have to.
    void bridgeDoesNotKeepOneWaiting()
    {
        // Three of them at once, each in a session of its own.
        struct Bridge {
            QTemporaryDir dir;
            QProcess      process;
            QElapsedTimer clock;
        } bridges[3];
        for (int i = 0; i < 3; ++i) {
            Bridge &b = bridges[i];
            const auto put = [&b](const char *name, const QByteArray &content) { FakeRelease::put(b.dir.filePath(QLatin1String(name)), content); };
            put("bin/pactl", "#!/bin/sh\nprintf '1\\talsa.usb\\tX\\n'\n");
            put("bin/pw-loopback", "#!/bin/sh\necho connected\n");
            put("config/pipecast/micsource", "alsa.usb\n");
            const QString note = b.dir.filePath(QStringLiteral("pipecast-bridge-now"));
            if (i > 0) {
                put("pipecast-bridge-now", "");
            }
            if (i == 2) { // left behind by somebody long ago
                QFile old(note);
                QVERIFY(old.open(QIODevice::ReadWrite));
                QVERIFY(old.setFileTime(QDateTime::currentDateTime().addSecs(-600), QFileDevice::FileModificationTime));
            }
            QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
            env.insert(QStringLiteral("PATH"), b.dir.filePath(QStringLiteral("bin")) + QLatin1Char(':') + env.value(QStringLiteral("PATH")));
            env.insert(QStringLiteral("XDG_CONFIG_HOME"), b.dir.filePath(QStringLiteral("config")));
            env.insert(QStringLiteral("XDG_RUNTIME_DIR"), b.dir.path());
            env.insert(QStringLiteral("PIPECAST_BRIDGE_DELAY"), QStringLiteral("3"));
            b.process.setProcessEnvironment(env);
            b.process.setProcessChannelMode(QProcess::MergedChannels);
        }
        for (Bridge &b : bridges) {
            b.clock.start();
            b.process.start(QStringLiteral("bash"), {QStringLiteral(PIPECAST_SOURCE "/systemd/pipecast-micbridge")});
        }
        qint64 took[3] = {};
        QTRY_VERIFY_WITH_TIMEOUT([&] {
            bool all = true;
            for (int i = 0; i < 3; ++i) {
                if (took[i] == 0 && bridges[i].process.state() == QProcess::NotRunning) {
                    took[i] = bridges[i].clock.elapsed();
                }
                all = all && took[i] > 0;
            }
            return all;
        }(), 15000);
        for (Bridge &b : bridges) {
            const QByteArray said = b.process.readAll();
            QVERIFY2(said.endsWith("connected\n"), said.constData());
            QVERIFY(!QFile::exists(b.dir.filePath(QStringLiteral("pipecast-bridge-now")))); // good for one time
        }
        QVERIFY2(took[1] < 2500, qPrintable(QString::number(took[1])));
        QVERIFY(took[0] > 6000 && took[2] > 6000); // three seconds, and steady for five
    }

    /// Everything the service of the keys is made of comes along with the program.
    /// It used to be nowhere but in the source.
    void installedCopyBringsTheKeyService()
    {
        const QString script = contentsOf("scripts/install.sh");
        for (const char *file : {"/bin/pipecast-hotkeyd\"", "/scripts/install-hotkeyd.sh\"", "/systemd/pipecast-hotkeyd.service\""}) {
            QVERIFY2(script.contains(QStringLiteral("\"$DATA_DIR") + QLatin1String(file)), file);
        }
        // And it is found by whoever is to put it in its place.
        QTemporaryDir dir;
        const QByteArray before = qgetenv("PIPECAST_HOTKEYD_INSTALLER");
        const auto restore = qScopeGuard([&before] { qputenv("PIPECAST_HOTKEYD_INSTALLER", before); });
        const QString installer = dir.filePath(QStringLiteral("scripts/install-hotkeyd.sh"));
        qputenv("PIPECAST_HOTKEYD_INSTALLER", installer.toUtf8());
        QVERIFY(HotkeyClient::installScript().isEmpty());
        FakeRelease::put(installer, "#!/bin/sh\n");
        QVERIFY(HotkeyClient::installScript().isEmpty()); // there is nothing for it to install
        QCOMPARE(HotkeyClient::installCommand(), QStringLiteral("sudo ./scripts/install-hotkeyd.sh"));
        FakeRelease::put(dir.filePath(QStringLiteral("bin/pipecast-hotkeyd")), "#!/bin/sh\n");
        QCOMPARE(HotkeyClient::installScript(), QFileInfo(installer).canonicalFilePath());
        QCOMPARE(HotkeyClient::installCommand(), QStringLiteral("sudo ") + QFileInfo(installer).canonicalFilePath());
    }
};

QTEST_MAIN(Library)
#include "library.moc"
