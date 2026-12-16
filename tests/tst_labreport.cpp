#include "LabReport.h"
#include "Language.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

#ifdef Q_OS_WIN
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

using namespace mb;

class TstLabReport : public QObject
{
    Q_OBJECT

    static LabReportContent sampleContent()
    {
        LabReportContent c;
        c.projectName = QStringLiteral("Tank <1>");
        c.created = QDateTime(QDate(2026, 11, 5), QTime(14, 30, 0));
        c.server = QStringLiteral("127.0.0.1:1502, unit 1");
        c.appVersion = QStringLiteral("1.4.1");
        c.analysisArea = QStringLiteral("Open loop");
        const auto section = [](LabReportSection::Kind k, const QString &title) {
            LabReportSection s;
            s.kind = k;
            s.title = title;
            s.html = QStringLiteral("<p>body of %1</p>").arg(title);
            return s;
        };
        c.sections << section(LabReportSection::Kind::Settings, QStringLiteral("SecSettings"))
                   << section(LabReportSection::Kind::Results, QStringLiteral("SecResults"))
                   << section(LabReportSection::Kind::Checks, QStringLiteral("SecChecks"))
                   << section(LabReportSection::Kind::Tuning, QStringLiteral("SecTuning"))
                   << section(LabReportSection::Kind::Performance, QStringLiteral("SecPerformance"))
                   << section(LabReportSection::Kind::Kept, QStringLiteral("SecKept"))
                   << section(LabReportSection::Kind::WriteLog, QStringLiteral("SecWriteLog"));
        return c;
    }

    static QImage sampleImage()
    {
        QImage img(300, 150, QImage::Format_ARGB32);
        img.fill(Qt::blue);
        return img;
    }

    static const QList<LabReportSection::Kind> &allKinds()
    {
        static const QList<LabReportSection::Kind> kinds{
            LabReportSection::Kind::Settings, LabReportSection::Kind::Results,
            LabReportSection::Kind::Checks, LabReportSection::Kind::Tuning,
            LabReportSection::Kind::Performance, LabReportSection::Kind::Kept,
            LabReportSection::Kind::WriteLog};
        return kinds;
    }

private slots:
    void initTestCase()
    {
        QCoreApplication::setOrganizationName(QStringLiteral("ModbusControlTests"));
        QCoreApplication::setApplicationName(QStringLiteral("tst_labreport"));
        QSettings().clear();
        installTranslators(QStringLiteral("en"));
    }

    void cleanupTestCase()
    {
        QSettings().clear();
        installTranslators(QStringLiteral("en"));
    }

    void init() { QSettings().clear(); }

    void htmlHeaderAndEscaping()
    {
        LabReportOptions o;
        o.students = QStringLiteral("Ann <script>alert(1)</script> & Bob");
        o.group = QStringLiteral("G\"1\"");
        o.title = QStringLiteral("My <b>lab</b>");
        const QString html = labReportHtml(o, sampleContent());
        QVERIFY(!html.contains(QStringLiteral("<script>")));
        QVERIFY(html.contains(QStringLiteral("&lt;script&gt;alert(1)&lt;/script&gt; &amp; Bob")));
        QVERIFY(html.contains(QStringLiteral("<h1>My &lt;b&gt;lab&lt;/b&gt;</h1>")));
        QVERIFY(html.contains(QStringLiteral("Tank &lt;1&gt;")));
        QVERIFY(html.contains(QStringLiteral("127.0.0.1:1502, unit 1")));
        QVERIFY(html.contains(QStringLiteral("1.4.1")));
        QVERIFY(html.contains(QStringLiteral("Open loop")));
        QVERIFY(html.contains(QStringLiteral("Students")));
        QVERIFY(html.contains(QStringLiteral("2026")));
    }

    void defaultTitle()
    {
        const QString html = labReportHtml(LabReportOptions{}, sampleContent());
        QVERIFY(html.contains(QStringLiteral("<h1>Lab report</h1>")));
    }

    void sectionOrderAndIncludeFlags()
    {
        LabReportOptions o;
        QString html = labReportHtml(o, sampleContent());
        int last = -1;
        for (const char *name : {"SecSettings", "SecResults", "SecChecks", "SecTuning",
                                 "SecPerformance", "SecKept", "SecWriteLog"}) {
            const int at = html.indexOf(QLatin1String(name));
            QVERIFY2(at > last, name);
            last = at;
        }
        o.includeResults = false;
        o.includeKept = false;
        o.includeWriteLog = false;
        html = labReportHtml(o, sampleContent());
        QVERIFY(!html.contains(QStringLiteral("SecResults")));
        QVERIFY(!html.contains(QStringLiteral("SecKept")));
        QVERIFY(!html.contains(QStringLiteral("SecWriteLog")));
        QVERIFY(html.contains(QStringLiteral("SecSettings")));
        QVERIFY(html.contains(QStringLiteral("SecTuning")));
    }

    void graphOnlyWithImage()
    {
        LabReportOptions o;
        LabReportContent c = sampleContent();
        QVERIFY(!labReportHtml(o, c).contains(QStringLiteral("labreport://graph")));
        c.graph = sampleImage();
        QVERIFY(labReportHtml(o, c).contains(QStringLiteral("<img src=\"labreport://graph\"")));
        o.includeGraph = false;
        QVERIFY(!labReportHtml(o, c).contains(QStringLiteral("labreport://graph")));
    }

    void graphNoteWhenRenderFailed()
    {
        LabReportOptions o;
        LabReportContent c = sampleContent();
        c.graphNote = QStringLiteral("The graph <could not> be rendered.");
        QString html = labReportHtml(o, c);
        QVERIFY(html.contains(QStringLiteral("<h2>Graph</h2><p>The graph &lt;could not&gt; be rendered.</p>")));
        o.includeGraph = false;
        QVERIFY(!labReportHtml(o, c).contains(QStringLiteral("rendered")));
        c.graph = sampleImage();
        o.includeGraph = true;
        QVERIFY(!labReportHtml(o, c).contains(QStringLiteral("rendered")));
    }

    void commentsParagraphs()
    {
        LabReportOptions o;
        o.comments = QStringLiteral("First <line>\nsecond line\n\n\nThird & last\r\n\r\nFourth");
        const QString html = labReportHtml(o, sampleContent());
        QVERIFY(html.contains(QStringLiteral("<p>First &lt;line&gt;<br/>second line</p>")));
        QVERIFY(html.contains(QStringLiteral("<p>Third &amp; last</p>")));
        QVERIFY(html.contains(QStringLiteral("<p>Fourth</p>")));
        o.comments.clear();
        QVERIFY(!labReportHtml(o, sampleContent()).contains(QStringLiteral("Comments")));
    }

    void frenchFixedTexts()
    {
        QVERIFY(installTranslators(QStringLiteral("fr")));
        const QString students = QCoreApplication::translate("mb::LabReport", "Students");
        const QString html = labReportHtml(LabReportOptions{}, sampleContent());
        LabReportOptions o;
        o.comments = QStringLiteral("x");
        const QString htmlWithComments = labReportHtml(o, sampleContent());
        LabReportDialog dlg(LabReportOptions{}, allKinds(), true);
        const QString exportText = dlg.findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->text();
        const QString tuningTip = LabReportDialog(LabReportOptions{}, {}, false)
                                      .findChild<QCheckBox *>(QStringLiteral("tuningCheck"))->toolTip();
        installTranslators(QStringLiteral("en"));
        QVERIFY(students != QLatin1String("Students"));
        QVERIFY(html.contains(students));
        QVERIFY(!html.contains(QStringLiteral(">Students<")));
        QVERIFY(!htmlWithComments.contains(QStringLiteral("<h2>Comments</h2>")));
        QVERIFY(htmlWithComments.contains(QStringLiteral("<h2>Commentaires</h2>")));
        QVERIFY(!html.contains(QStringLiteral("<h1>Lab report</h1>")));
        QVERIFY(exportText != QLatin1String("Export PDF..."));
        QVERIFY(!tuningTip.startsWith(QStringLiteral("This analysis area has no")));
    }

    void pdfWritten()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        LabReportOptions o;
        o.students = QStringLiteral("Ann");
        o.comments = QStringLiteral("Some comments");
        LabReportContent c = sampleContent();
        c.graph = sampleImage();
        for (const QPageSize::PageSizeId size : {QPageSize::Letter, QPageSize::A4}) {
            o.pageSize = size;
            const QString path = dir.filePath(QStringLiteral("r%1.pdf").arg(int(size)));
            QString error;
            QVERIFY2(writeLabReportPdf(path, o, c, &error), qPrintable(error));
            QFile f(path);
            QVERIFY(f.open(QIODevice::ReadOnly));
            QVERIFY(f.size() > 0);
            QCOMPARE(f.read(4), QByteArray("%PDF"));
        }
    }

    void pdfUnwritablePath()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("missing/folder/r.pdf"));
        QString error;
        QVERIFY(!writeLabReportPdf(path, LabReportOptions{}, sampleContent(), &error));
        QVERIFY(error.startsWith(QStringLiteral("Could not write")));
        QVERIFY(error.contains(QStringLiteral("r.pdf")));
        QVERIFY(!QFileInfo::exists(path));
    }

    void pdfTargetIsFolder()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("r.pdf"));
        QVERIFY(QDir(dir.path()).mkdir(QStringLiteral("r.pdf")));
        QString error;
        QVERIFY(!writeLabReportPdf(path, LabReportOptions{}, sampleContent(), &error));
        QVERIFY(error.startsWith(QStringLiteral("Could not write")));
    }

#ifdef Q_OS_WIN
    void pdfOldFileLocked()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("r.pdf"));
        QString error;
        QVERIFY2(writeLabReportPdf(path, LabReportOptions{}, sampleContent(), &error), qPrintable(error));
        // Like a PDF viewer: open for reading, sharing reading only (no write, no delete).
        HANDLE h = CreateFileW(reinterpret_cast<LPCWSTR>(QDir::toNativeSeparators(path).utf16()),
                               GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                               FILE_ATTRIBUTE_NORMAL, nullptr);
        QVERIFY(h != INVALID_HANDLE_VALUE);
        const bool ok = writeLabReportPdf(path, LabReportOptions{}, sampleContent(), &error);
        CloseHandle(h);
        QVERIFY(!ok);
        QVERIFY(error.startsWith(QStringLiteral("Could not write")));
    }
#endif

    void dialogObjectNames()
    {
        LabReportOptions initial;
        initial.students = QStringLiteral("Ann");
        initial.comments = QStringLiteral("hello");
        LabReportDialog dlg(initial, allKinds(), true);
        QCOMPARE(dlg.objectName(), QStringLiteral("labReportDialog"));
        for (const char *name : {"studentsEdit", "groupEdit", "titleEdit"})
            QVERIFY2(dlg.findChild<QLineEdit *>(QLatin1String(name)), name);
        QVERIFY(dlg.findChild<QPlainTextEdit *>(QStringLiteral("commentsEdit")));
        for (const char *name : {"graphCheck", "settingsCheck", "resultsCheck", "checksCheck",
                                 "tuningCheck", "performanceCheck", "keptCheck", "writeLogCheck"}) {
            auto *box = dlg.findChild<QCheckBox *>(QLatin1String(name));
            QVERIFY2(box, name);
            QVERIFY2(box->isEnabled(), name);
            QVERIFY2(box->isChecked(), name);
        }
        auto *combo = dlg.findChild<QComboBox *>(QStringLiteral("pageSizeCombo"));
        QVERIFY(combo);
        QCOMPARE(combo->count(), 2);
        auto *buttons = dlg.findChild<QDialogButtonBox *>();
        QVERIFY(buttons);
        QCOMPARE(buttons->button(QDialogButtonBox::Ok)->text(), QStringLiteral("Export PDF..."));
        const LabReportOptions out = dlg.options();
        QCOMPARE(out.students, QStringLiteral("Ann"));
        QCOMPARE(out.comments, QStringLiteral("hello"));
    }

    void dialogDisablesMissingSections()
    {
        LabReportDialog dlg(LabReportOptions{},
                            {LabReportSection::Kind::Settings, LabReportSection::Kind::Results,
                             LabReportSection::Kind::Checks, LabReportSection::Kind::WriteLog},
                            false);
        for (const char *name : {"graphCheck", "tuningCheck", "performanceCheck", "keptCheck"}) {
            auto *box = dlg.findChild<QCheckBox *>(QLatin1String(name));
            QVERIFY2(box, name);
            QVERIFY2(!box->isEnabled(), name);
            QVERIFY2(!box->toolTip().isEmpty(), name);
        }
        QVERIFY(dlg.findChild<QCheckBox *>(QStringLiteral("tuningCheck"))
                    ->toolTip().startsWith(QStringLiteral("This analysis area has no")));
        for (const char *name : {"settingsCheck", "resultsCheck", "checksCheck", "writeLogCheck"})
            QVERIFY2(dlg.findChild<QCheckBox *>(QLatin1String(name))->isEnabled(), name);
    }

    void dialogEditsAndOptionsRoundTrip()
    {
        LabReportDialog dlg(LabReportOptions{}, allKinds(), true);
        dlg.findChild<QLineEdit *>(QStringLiteral("studentsEdit"))->setText(QStringLiteral("  Ann, Bob "));
        dlg.findChild<QLineEdit *>(QStringLiteral("groupEdit"))->setText(QStringLiteral("B2"));
        dlg.findChild<QLineEdit *>(QStringLiteral("titleEdit"))->setText(QStringLiteral("Lab 3"));
        dlg.findChild<QPlainTextEdit *>(QStringLiteral("commentsEdit"))
            ->setPlainText(QStringLiteral("a\n\nb"));
        dlg.findChild<QCheckBox *>(QStringLiteral("keptCheck"))->setChecked(false);
        dlg.findChild<QCheckBox *>(QStringLiteral("graphCheck"))->setChecked(false);
        dlg.findChild<QComboBox *>(QStringLiteral("pageSizeCombo"))->setCurrentIndex(1);
        const LabReportOptions o = dlg.options();
        QCOMPARE(o.students, QStringLiteral("Ann, Bob"));
        QCOMPARE(o.group, QStringLiteral("B2"));
        QCOMPARE(o.title, QStringLiteral("Lab 3"));
        QCOMPARE(o.comments, QStringLiteral("a\n\nb"));
        QVERIFY(!o.includeKept);
        QVERIFY(!o.includeGraph);
        QVERIFY(o.includeResults);
        QCOMPARE(o.pageSize, QPageSize::A4);

        // A dialog built from options shows them again.
        LabReportDialog again(o, allKinds(), true);
        QCOMPARE(again.options(), o);
    }

    void settingsPersistence()
    {
        // Defaults: everything included, a known page size.
        const LabReportOptions defaults = readLabReportOptions();
        QVERIFY(defaults.includeGraph && defaults.includeWriteLog && defaults.includeKept);
        QVERIFY(defaults.pageSize == QPageSize::Letter || defaults.pageSize == QPageSize::A4);

        LabReportOptions o;
        o.students = QStringLiteral("Ann");
        o.group = QStringLiteral("G7");
        o.title = QStringLiteral("T");
        o.comments = QStringLiteral("not saved");
        o.includeChecks = false;
        o.includeTuning = false;
        o.includeWriteLog = false;
        o.pageSize = QPageSize::A4;
        writeLabReportOptions(o);
        QSettings().sync();

        const LabReportOptions back = readLabReportOptions();
        LabReportOptions expected = o;
        expected.comments.clear();
        QCOMPARE(back, expected);

        QSettings s;
        QCOMPARE(s.value(QStringLiteral("labReport/students")).toString(), QStringLiteral("Ann"));
        QVERIFY(s.contains(QStringLiteral("labReport/pageSize")));
        QVERIFY(!s.contains(QStringLiteral("labReport/comments")));
        const QStringList keys = s.allKeys().filter(QStringLiteral("labReport/include/"));
        QCOMPARE(keys.size(), 8);
    }
};

QTEST_MAIN(TstLabReport)
#include "tst_labreport.moc"
