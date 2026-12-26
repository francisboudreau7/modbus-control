#pragma once

#include "RegisterScan.h"
#include "Tag.h"

#include <QDialog>

#include <memory>

class TstRegisterExplorer;

namespace mb {

/// "Explore registers" window (Tools > Explore registers..., not modal): reads a range and shows
/// which addresses the device serves. It never writes.
///
/// Children (object names, for tests):
/// - "areaCombo" (the four areas with areaLabel() texts, holding registers first), "startEdit" (shown
///   with the numbering base), "countSpin" (1..2000 registers / 1..8000 bits; 100 at start),
///   "budgetSpin" "At most ... requests" (1..10000; 500 at start).
/// - "readButton" "Read" (enabled while connected, with a valid range and no scan running),
///   "stopButton" "Stop" (while a scan runs), "progressBar".
/// - "resultTable" (QTableView over a model, read-only, extended row selection): "Address" ("HR 100"),
///   "Unsigned", "Signed", "Hex", "Binary", and for registers "32-bit" with the type chosen in
///   "wideTypeCombo" (float32, int32, uint32) and "wideOrderCombo" (ABCD, CDAB, BADC, DCBA): the
///   value of this register and the next one, empty when the next one was not read. Bit areas show
///   "Address" and "State" (ON/OFF) only.
///   Cells that are not values say why: "refused (02 illegal data address)", "no reply", "not
///   tried" (or "not tried alone (its group was refused: ...)"); each state has its background colour, readable in light and dark palettes. PairOnly
///   rows show their value and the tooltip "Readable only together with its neighbour, as a 32-bit
///   value".
/// - "summaryLabel": e.g. "100 addresses: 60 readable, 40 refused · 14 requests · at most 64
///   registers per request"; for an incomplete scan why it ended; and, for 8 or more consecutive
///   registers that read 0: "HR 40-60 read 0: possibly not used (some devices answer 0 for missing
///   registers)".
/// - "createTagButton" "Create tag from selection...": enabled for one selected readable address
///   (bool in bit areas, int16 otherwise) or two consecutive readable registers (the type and order
///   of the 32-bit combos), unless disabled by setCreateTagAllowed(false).
/// - "copyButton" "Copy selection": the selected rows as tab-separated text with a header.
class RegisterExplorer : public QDialog
{
    Q_OBJECT
public:
    explicit RegisterExplorer(QWidget *parent = nullptr);
    ~RegisterExplorer() override;

    void setConnected(bool connected);
    /// 0 or 1, the register numbering; start and table keep the same protocol addresses.
    void setAddressBase(int base);
    /// False while the tag configuration is locked or cannot be changed; reason = the tooltip.
    void setCreateTagAllowed(bool allowed, const QString &reason = {});

    /// Of the scan asked for with scanRequested; ignored when none runs.
    void onScanProgress(int decided, int total);
    void onScanFinished(const mb::ScanResult &result);

signals:
    /// Read was clicked. Exactly one onScanFinished is expected.
    void scanRequested(mb::Area area, quint16 start, int count, const mb::ScanBudget &budget);
    /// Stop was clicked (or the window closed while a scan runs).
    void cancelRequested();
    /// Area, address, type and byteOrder are set, the rest is default.
    void createTagRequested(const mb::Tag &prototype);

private:
    friend class ::TstRegisterExplorer;
    // Implementation-defined; the private section may change freely.
    struct Private;
    std::unique_ptr<Private> d;
};

} // namespace mb
