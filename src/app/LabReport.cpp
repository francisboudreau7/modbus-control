#include "LabReport.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFont>
#include <QUrl>
#include <QtMath>

#include <iterator>
#include <QFormLayout>
#include <QLineEdit>
#include <QLocale>
#include <QMarginsF>
#include <QPageLayout>
#include <QPlainTextEdit>
#include <QPrinter>
#include <QPushButton>
#include <QSettings>
#include <QSizeF>
#include <QTextDocument>
#include <QVBoxLayout>

namespace mb {

namespace {

/// Carries the translation context "mb::LabReport" for lupdate.
struct LabReportTexts {
    Q_DECLARE_TR_FUNCTIONS(mb::LabReport)
};

/// Width of the graph in document units (96 dpi pixels) when no page is known: A4 text width.
constexpr int kDefaultGraphWidth = 680;
constexpr double kMarginMm = 15.0;

QString esc(const QString &text) { return text.toHtmlEscaped(); }

/// Escaped text with line breaks kept.
QString escLines(const QString &text)
{
    QString out = esc(text);
    out.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    out.replace(QLatin1Char('\r'), QLatin1Char('\n'));
    out.replace(QLatin1Char('\n'), QStringLiteral("<br/>"));
    return out;
}

QString buildHtml(const LabReportOptions &options, const LabReportContent &content, int graphWidth)
{
    QString h;
    h += QStringLiteral(
        "<html><head><meta charset=\"utf-8\"/><style>"
        "body { font-size: 10pt; }"
        "table { border-collapse: collapse; }"
        "th, td { border: 1px solid #808080; padding: 3px; }"
        "th { font-weight: bold; background-color: #e0e0e0; }"
        "h1 { font-size: 18pt; }"
        "h2 { font-size: 13pt; }"
        "</style></head><body>");

    const QString title = options.title.trimmed().isEmpty() ? LabReportTexts::tr("Lab report") : options.title.trimmed();
    h += QStringLiteral("<h1>%1</h1>").arg(esc(title));

    const auto row = [](const QString &label, const QString &value) {
        return QStringLiteral("<tr><td><b>%1</b></td><td>%2</td></tr>").arg(esc(label), escLines(value));
    };
    h += QStringLiteral("<table width=\"100%\" cellspacing=\"0\" cellpadding=\"3\">");
    h += row(LabReportTexts::tr("Students"), options.students);
    h += row(LabReportTexts::tr("Group"), options.group);
    h += row(LabReportTexts::tr("Date"), QLocale().toString(content.created, QLocale::LongFormat));
    h += row(LabReportTexts::tr("Project"), content.projectName);
    h += row(LabReportTexts::tr("Server"), content.server);
    h += row(LabReportTexts::tr("App version"), content.appVersion);
    h += row(LabReportTexts::tr("Analysis area"), content.analysisArea);
    h += QStringLiteral("</table>");

    const QString comments = options.comments.trimmed();
    if (!comments.isEmpty()) {
        h += QStringLiteral("<h2>%1</h2>").arg(esc(LabReportTexts::tr("Comments")));
        QString normalized = comments;
        normalized.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
        normalized.replace(QLatin1Char('\r'), QLatin1Char('\n'));
        // Paragraphs are separated by blank lines (lines with only blanks count as blank).
        QStringList paragraphs;
        QStringList current;
        for (const QString &line : normalized.split(QLatin1Char('\n'))) {
            if (line.trimmed().isEmpty()) {
                if (!current.isEmpty())
                    paragraphs << current.join(QLatin1Char('\n'));
                current.clear();
            } else {
                current << line;
            }
        }
        if (!current.isEmpty())
            paragraphs << current.join(QLatin1Char('\n'));
        for (const QString &p : paragraphs)
            h += QStringLiteral("<p>%1</p>").arg(escLines(p));
    }

    if (options.includeGraph && !content.graph.isNull()) {
        h += QStringLiteral("<h2>%1</h2>").arg(esc(LabReportTexts::tr("Graph")));
        h += QStringLiteral("<p><img src=\"labreport://graph\" width=\"%1\"/></p>").arg(graphWidth);
    } else if (options.includeGraph && !content.graphNote.isEmpty()) {
        h += QStringLiteral("<h2>%1</h2>").arg(esc(LabReportTexts::tr("Graph")));
        h += QStringLiteral("<p>%1</p>").arg(esc(content.graphNote));
    }

    for (const LabReportSection &s : content.sections) {
        bool included = false;
        switch (s.kind) {
        case LabReportSection::Kind::Settings: included = options.includeSettings; break;
        case LabReportSection::Kind::Results: included = options.includeResults; break;
        case LabReportSection::Kind::Checks: included = options.includeChecks; break;
        case LabReportSection::Kind::Tuning: included = options.includeTuning; break;
        case LabReportSection::Kind::Performance: included = options.includePerformance; break;
        case LabReportSection::Kind::Kept: included = options.includeKept; break;
        case LabReportSection::Kind::WriteLog: included = options.includeWriteLog; break;
        }
        if (!included)
            continue;
        h += QStringLiteral("<h2>%1</h2>").arg(esc(s.title));
        h += s.html;
    }
    h += QStringLiteral("</body></html>");
    return h;
}

QPageSize::PageSizeId normalizedPageSize(int id)
{
    return id == int(QPageSize::A4) ? QPageSize::A4 : QPageSize::Letter;
}

QPageSize::PageSizeId defaultPageSize()
{
    switch (QLocale::system().territory()) {
    case QLocale::UnitedStates:
    case QLocale::Canada:
    case QLocale::Mexico:
    case QLocale::Philippines:
        return QPageSize::Letter;
    default:
        return QPageSize::A4;
    }
}

struct CheckSpec {
    const char *objectName;
    LabReportSection::Kind kind;
    bool LabReportOptions::*member;
    const char *settingsName;
};

const CheckSpec kSpecs[] = {
    {"graphCheck", LabReportSection::Kind::Results, &LabReportOptions::includeGraph, "graph"},
    {"settingsCheck", LabReportSection::Kind::Settings, &LabReportOptions::includeSettings, "settings"},
    {"resultsCheck", LabReportSection::Kind::Results, &LabReportOptions::includeResults, "results"},
    {"checksCheck", LabReportSection::Kind::Checks, &LabReportOptions::includeChecks, "checks"},
    {"tuningCheck", LabReportSection::Kind::Tuning, &LabReportOptions::includeTuning, "tuning"},
    {"performanceCheck", LabReportSection::Kind::Performance, &LabReportOptions::includePerformance,
     "performance"},
    {"keptCheck", LabReportSection::Kind::Kept, &LabReportOptions::includeKept, "kept"},
    {"writeLogCheck", LabReportSection::Kind::WriteLog, &LabReportOptions::includeWriteLog, "writeLog"},
};
constexpr int kGraphIndex = 0;

QString checkLabel(int i)
{
    switch (i) {
    case 0: return LabReportTexts::tr("Graph (Trend with the analysis overlays)");
    case 1: return LabReportTexts::tr("Settings (signals, cursors, method)");
    case 2: return LabReportTexts::tr("Results");
    case 3: return LabReportTexts::tr("Checks");
    case 4: return LabReportTexts::tr("Tuning");
    case 5: return LabReportTexts::tr("Performance (measured and predicted)");
    case 6: return LabReportTexts::tr("Kept results");
    default: return LabReportTexts::tr("Write log (between the cursors)");
    }
}

QString sectionName(int i)
{
    switch (i) {
    case 1: return LabReportTexts::tr("settings");
    case 2: return LabReportTexts::tr("results");
    case 3: return LabReportTexts::tr("checks");
    case 4: return LabReportTexts::tr("tuning");
    case 5: return LabReportTexts::tr("performance");
    case 6: return LabReportTexts::tr("kept results");
    default: return LabReportTexts::tr("write log");
    }
}

} // namespace

QString labReportHtml(const LabReportOptions &options, const LabReportContent &content)
{
    return buildHtml(options, content, kDefaultGraphWidth);
}

bool writeLabReportPdf(const QString &path, const LabReportOptions &options,
                       const LabReportContent &content, QString *error)
{
    const auto fail = [&] {
        if (error)
            *error = LabReportTexts::tr("Could not write %1").arg(QDir::toNativeSeparators(path));
        return false;
    };
    if (path.trimmed().isEmpty())
        return fail();

    // QTextDocument::print() reports nothing, so an old file that cannot be replaced (open in a PDF
    // viewer, a folder with that name) would look like a successful write. Remove it first.
    const QFileInfo existing(path);
    if (existing.isDir())
        return fail();
    if (existing.exists() && !QFile::remove(path))
        return fail();

    QPrinter printer(QPrinter::HighResolution);
    printer.setOutputFormat(QPrinter::PdfFormat);
    printer.setOutputFileName(path);
    printer.setPageSize(QPageSize(normalizedPageSize(options.pageSize)));
    printer.setPageOrientation(QPageLayout::Portrait);
    printer.setPageMargins(QMarginsF(kMarginMm, kMarginMm, kMarginMm, kMarginMm), QPageLayout::Millimeter);

    // The document is laid out in 96 dpi units; QTextDocument::print() scales to the printer.
    const QSizeF pageMm = printer.pageLayout().paintRect(QPageLayout::Millimeter).size();
    const QSizeF bodyPx(pageMm.width() * 96.0 / 25.4, pageMm.height() * 96.0 / 25.4);

    QTextDocument doc;
    QFont font = doc.defaultFont();
    font.setPointSizeF(10.0);
    doc.setDefaultFont(font);
    doc.setPageSize(bodyPx);
    doc.setDocumentMargin(0);
    if (!content.graph.isNull())
        doc.addResource(QTextDocument::ImageResource, QUrl(QStringLiteral("labreport://graph")),
                        QVariant::fromValue(content.graph));
    doc.setHtml(buildHtml(options, content, qFloor(bodyPx.width())));
    doc.print(&printer);

    const QFileInfo info(path);
    if (!info.exists() || info.size() <= 0)
        return fail();
    return true;
}

LabReportDialog::LabReportDialog(const LabReportOptions &initial,
                                 const QList<LabReportSection::Kind> &available, bool hasGraph,
                                 QWidget *parent)
    : QDialog(parent)
{
    setObjectName(QStringLiteral("labReportDialog"));
    setWindowTitle(LabReportTexts::tr("Lab report"));

    m_studentsEdit = new QLineEdit(initial.students, this);
    m_studentsEdit->setObjectName(QStringLiteral("studentsEdit"));
    m_groupEdit = new QLineEdit(initial.group, this);
    m_groupEdit->setObjectName(QStringLiteral("groupEdit"));
    m_titleEdit = new QLineEdit(initial.title, this);
    m_titleEdit->setObjectName(QStringLiteral("titleEdit"));
    m_titleEdit->setPlaceholderText(LabReportTexts::tr("Lab report"));
    m_commentsEdit = new QPlainTextEdit(initial.comments, this);
    m_commentsEdit->setObjectName(QStringLiteral("commentsEdit"));
    m_commentsEdit->setTabChangesFocus(true);

    m_pageSizeCombo = new QComboBox(this);
    m_pageSizeCombo->setObjectName(QStringLiteral("pageSizeCombo"));
    m_pageSizeCombo->addItem(LabReportTexts::tr("Letter"), int(QPageSize::Letter));
    m_pageSizeCombo->addItem(LabReportTexts::tr("A4"), int(QPageSize::A4));
    m_pageSizeCombo->setCurrentIndex(normalizedPageSize(initial.pageSize) == QPageSize::A4 ? 1 : 0);

    auto *form = new QFormLayout;
    form->addRow(LabReportTexts::tr("Students:"), m_studentsEdit);
    form->addRow(LabReportTexts::tr("Group:"), m_groupEdit);
    form->addRow(LabReportTexts::tr("Title:"), m_titleEdit);
    form->addRow(LabReportTexts::tr("Comments:"), m_commentsEdit);

    auto *checks = new QVBoxLayout;
    for (int i = 0; i < int(std::size(kSpecs)); ++i) {
        const CheckSpec &spec = kSpecs[i];
        auto *box = new QCheckBox(checkLabel(i), this);
        box->setObjectName(QString::fromLatin1(spec.objectName));
        box->setChecked(initial.*(spec.member));
        const bool enabled = i == kGraphIndex ? hasGraph : available.contains(spec.kind);
        if (!enabled) {
            box->setEnabled(false);
            box->setToolTip(i == kGraphIndex ? LabReportTexts::tr("There is no graph to include.")
                                              : LabReportTexts::tr("This analysis area has no %1 section.")
                                                    .arg(sectionName(i)));
        }
        m_checks << box;
        checks->addWidget(box);
    }
    form->addRow(LabReportTexts::tr("Include:"), checks);
    form->addRow(LabReportTexts::tr("Page size:"), m_pageSizeCombo);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Ok)->setText(LabReportTexts::tr("Export PDF..."));
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto *layout = new QVBoxLayout(this);
    layout->addLayout(form);
    layout->addWidget(buttons);
}

LabReportOptions LabReportDialog::options() const
{
    LabReportOptions o;
    o.students = m_studentsEdit->text().trimmed();
    o.group = m_groupEdit->text().trimmed();
    o.title = m_titleEdit->text().trimmed();
    o.comments = m_commentsEdit->toPlainText();
    for (int i = 0; i < int(std::size(kSpecs)) && i < m_checks.size(); ++i)
        o.*(kSpecs[i].member) = m_checks.at(i)->isChecked();
    o.pageSize = normalizedPageSize(m_pageSizeCombo->currentData().toInt());
    return o;
}

LabReportOptions readLabReportOptions()
{
    QSettings s;
    LabReportOptions o;
    o.students = s.value(QStringLiteral("labReport/students")).toString();
    o.group = s.value(QStringLiteral("labReport/group")).toString();
    o.title = s.value(QStringLiteral("labReport/title")).toString();
    for (const CheckSpec &spec : kSpecs)
        o.*(spec.member) = s.value(QStringLiteral("labReport/include/%1").arg(QLatin1String(spec.settingsName)),
                                   true).toBool();
    o.pageSize = normalizedPageSize(
        s.value(QStringLiteral("labReport/pageSize"), int(defaultPageSize())).toInt());
    return o;
}

void writeLabReportOptions(const LabReportOptions &options)
{
    QSettings s;
    s.setValue(QStringLiteral("labReport/students"), options.students);
    s.setValue(QStringLiteral("labReport/group"), options.group);
    s.setValue(QStringLiteral("labReport/title"), options.title);
    for (const CheckSpec &spec : kSpecs)
        s.setValue(QStringLiteral("labReport/include/%1").arg(QLatin1String(spec.settingsName)),
                   options.*(spec.member));
    s.setValue(QStringLiteral("labReport/pageSize"), int(normalizedPageSize(options.pageSize)));
}

} // namespace mb
