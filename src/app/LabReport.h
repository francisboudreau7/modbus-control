#pragma once

#include <QCoreApplication>
#include <QDateTime>
#include <QDialog>
#include <QImage>
#include <QList>
#include <QPageSize>
#include <QString>

#include <functional>

class QCheckBox;
class QComboBox;
class QLineEdit;
class QPlainTextEdit;
class TstLabReport;

namespace mb {

/// v1.4.1: Export > Lab report (PDF)... A one-file PDF a student hands in: header, the Trend
/// graph with the analysis overlays, and the sections of the active analysis area. Texts are in the
/// interface language (tr() at build time).

/// What the student typed and which sections to include (the dialog remembers the last choices in
/// QSettings "labReport/..." except the comments).
struct LabReportOptions {
    QString students;   ///< one or more names, free text
    QString group;
    QString title;      ///< default "Lab report"
    QString comments;   ///< free text, kept as paragraphs (blank lines)
    bool includeGraph = true;
    bool includeSettings = true;    ///< signals, cursors, method / test settings
    bool includeResults = true;     ///< results table (open loop, closed loop or ultimate)
    bool includeChecks = true;
    bool includeTuning = true;      ///< tuning table in the chosen controller form
    bool includePerformance = true; ///< closed loop: measured / predicted table
    bool includeKept = true;        ///< kept open-loop results
    bool includeWriteLog = true;    ///< write log entries between the cursors
    QPageSize::PageSizeId pageSize = QPageSize::Letter; ///< Letter or A4
    friend bool operator==(const LabReportOptions &, const LabReportOptions &) = default;
};

/// One section of the report: a heading and an HTML fragment (escaped text, <p>, <table> with a
/// header row, <ul>). No scripts, no external resources.
struct LabReportSection {
    enum class Kind : quint8 { Settings, Results, Checks, Tuning, Performance, Kept, WriteLog };
    Kind kind = Kind::Results;
    QString title;
    QString html;
};

/// Everything the report shows besides the options.
struct LabReportContent {
    QString projectName;  ///< file name without folder, or "Untitled"
    QDateTime created;    ///< local time of the export
    QString server;       ///< "host:port, unit 1" as shown in the connection bar
    QString appVersion;   ///< mb::appVersion()
    QString analysisArea; ///< "Open loop" / "Closed loop" / "Ultimate test" (translated)
    QImage graph;         ///< the Trend with its overlays; null = no graph section
    QString graphNote;    ///< shown in place of the graph when it is null but was asked for (a failed render)
    QList<LabReportSection> sections; ///< in report order; filtered by the options' include flags
};

/// The full report as one HTML document (UTF-8, inline CSS for tables): title, header table
/// (students, group, date, project, server, app version, analysis area), comments, the graph
/// (an <img> referring to the resource name "labreport://graph", added by writeLabReportPdf()),
/// then the included sections in order. Every user text is escaped.
QString labReportHtml(const LabReportOptions &options, const LabReportContent &content);

/// Lays out labReportHtml() with QTextDocument on the options' page size (portrait, 15 mm
/// margins, the graph scaled to the text width) and prints it to a PDF at `path` with QPrinter
/// (QPrinter::PdfFormat, HighResolution). An existing file is removed first; if that fails (open in
/// a viewer, a folder with that name) or nothing is written: false + error ("Could not write <path>").
bool writeLabReportPdf(const QString &path, const LabReportOptions &options,
                       const LabReportContent &content, QString *error = nullptr);

/// The options dialog (object name "labReportDialog", title "Lab report"): "studentsEdit",
/// "groupEdit", "titleEdit", "commentsEdit" (QPlainTextEdit), one check box per include flag
/// ("graphCheck", "settingsCheck", "resultsCheck", "checksCheck", "tuningCheck",
/// "performanceCheck", "keptCheck", "writeLogCheck"; a section that the active area does not have
/// is disabled with a tooltip saying why), "pageSizeCombo" (Letter / A4). OK = "Export PDF...".
/// The caller asks for the file name after accept().
class LabReportDialog : public QDialog
{
    Q_OBJECT
public:
    /// `available` = the section kinds the active area can produce (others disabled); `hasGraph`
    /// false disables the graph check.
    LabReportDialog(const LabReportOptions &initial, const QList<LabReportSection::Kind> &available,
                    bool hasGraph, QWidget *parent = nullptr);
    LabReportOptions options() const;

private:
    friend class ::TstLabReport;
    QLineEdit *m_studentsEdit = nullptr;
    QLineEdit *m_groupEdit = nullptr;
    QLineEdit *m_titleEdit = nullptr;
    QPlainTextEdit *m_commentsEdit = nullptr;
    QList<QCheckBox *> m_checks;
    QComboBox *m_pageSizeCombo = nullptr;
};

/// QSettings helpers for the remembered options (everything except comments).
LabReportOptions readLabReportOptions();
void writeLabReportOptions(const LabReportOptions &options);

} // namespace mb
