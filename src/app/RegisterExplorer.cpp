#include "RegisterExplorer.h"

namespace mb {

struct RegisterExplorer::Private {
};

RegisterExplorer::RegisterExplorer(QWidget *parent) : QDialog(parent), d(std::make_unique<Private>())
{
    setWindowTitle(tr("Explore registers"));
}

RegisterExplorer::~RegisterExplorer() = default;

void RegisterExplorer::setConnected(bool) {}
void RegisterExplorer::setAddressBase(int) {}
void RegisterExplorer::setCreateTagAllowed(bool, const QString &) {}
void RegisterExplorer::onScanProgress(int, int) {}
void RegisterExplorer::onScanFinished(const ScanResult &) {}

} // namespace mb
