#include "LabReport.h"

// v1.4.1 stubs (contracts; implemented by the lab report task).

namespace mb {

QString labReportHtml(const LabReportOptions &options, const LabReportContent &content)
{
    Q_UNUSED(options);
    Q_UNUSED(content);
    return {};
}

bool writeLabReportPdf(const QString &path, const LabReportOptions &options,
                       const LabReportContent &content, QString *error)
{
    Q_UNUSED(options);
    Q_UNUSED(content);
    if (error)
        *error = QStringLiteral("Not implemented: %1").arg(path);
    return false;
}

LabReportDialog::LabReportDialog(const LabReportOptions &initial,
                                 const QList<LabReportSection::Kind> &available, bool hasGraph,
                                 QWidget *parent)
    : QDialog(parent)
{
    Q_UNUSED(initial);
    Q_UNUSED(available);
    Q_UNUSED(hasGraph);
    setObjectName(QStringLiteral("labReportDialog"));
}

LabReportOptions LabReportDialog::options() const { return {}; }

LabReportOptions readLabReportOptions() { return {}; }
void writeLabReportOptions(const LabReportOptions &options) { Q_UNUSED(options); }

} // namespace mb
