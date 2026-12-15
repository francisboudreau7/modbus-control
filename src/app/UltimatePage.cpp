#include "UltimatePage.h"

// v1.4.1 stub (contract; implemented by the Ultimate page task).

namespace mb {

UltimatePage::UltimatePage(analysis::Context *context, std::function<void()> userEdited,
                           QWidget *parent)
    : QWidget(parent)
    , m_ctx(context)
    , m_userEdited(std::move(userEdited))
{
    setObjectName(QStringLiteral("ultimatePage"));
}

UltimatePage::~UltimatePage() = default;

void UltimatePage::syncFromSettings() {}
void UltimatePage::recompute() {}
QString UltimatePage::resultError() const { return {}; }
void UltimatePage::setOverlaysShown(bool shown) { m_overlaysShown = shown; }
void UltimatePage::rebuildOverlays() {}
void UltimatePage::clearOverlays() {}
void UltimatePage::forgetOverlays() { m_overlayItems.clear(); }
QString UltimatePage::copyText() const { return {}; }
QString UltimatePage::readoutText() const { return {}; }
QList<LabReportSection> UltimatePage::reportSections() const { return {}; }

} // namespace mb
