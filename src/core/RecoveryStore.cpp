#include "RecoveryStore.h"

namespace mb {

struct RecoveryStore::Private {
    QString folder;
};

RecoveryStore::RecoveryStore(const QString &folder, QObject *parent)
    : QObject(parent), d(std::make_unique<Private>())
{
    d->folder = folder;
}

RecoveryStore::~RecoveryStore() = default;

QString RecoveryStore::defaultFolder() { return {}; }
QString RecoveryStore::folder() const { return d->folder; }
QList<RecoveryStore::Abandoned> RecoveryStore::findAbandoned() const { return {}; }
bool RecoveryStore::removeAbandoned(const QString &) { return false; }
bool RecoveryStore::adopt(const QString &) { return false; }
bool RecoveryStore::save(const Project &, const Recorder &, const SessionCursors &) { return false; }
bool RecoveryStore::isSaving() const { return false; }
bool RecoveryStore::hasFile() const { return false; }
void RecoveryStore::discard() {}

} // namespace mb
