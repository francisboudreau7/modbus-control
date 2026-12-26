#pragma once

#include "Frame.h"
#include "Tag.h"

#include <QList>
#include <QWidget>

#include <functional>
#include <memory>
#include <optional>

class TstTracePanel;

namespace mb {

/// Content of the "Communication" dock: every request sent to the device and its reply, byte by
/// byte. The last kMaxRecords exchanges are kept (oldest dropped first).
///
/// Children (object names, for tests):
/// - "traceTable" (QTableView over a model, read-only, single row selection, no sorting), newest at the
///   bottom; columns "Time" (hh:mm:ss.zzz), "Origin", "Summary" (frameSummary), "Request" (hex),
///   "Reply" (hex, "-" when there is none), "ms" (reply time, one decimal). Failed exchanges are
///   red (ForegroundRole #c62828, lighter on a dark theme). It follows new rows only while it is scrolled to the bottom.
/// - "filterCombo": "All", "Errors only", "Writes only", "Without polling", "Selected tag"
///   (exchanges that touch the selected tag's registers; shows nothing when no tag is selected).
///   The filter hides rows; it never drops records.
/// - "pauseButton" (checkable) "Pause": while paused the list does not change; the exchanges that
///   arrive are not kept, only counted.
/// - "statusLabel": "123 exchanges"; paused: "Paused · 45 not shown"; it also says when older ones
///   were dropped, and with a filter how many are shown: "123 exchanges · 4 shown".
/// - "clearButton" "Clear"; "saveButton" "Save...": writes the rows the filter shows to a UTF-8 text
///   file (a header with the date, then per exchange: time, origin, summary, "  > <hex>",
///   "  < <hex>").
/// - "bytesView": the selected exchange, request and reply, as hex with a background colour per
///   field; "fieldTable": its decodeFrame() fields: bytes, name, value, with the same colours.
///   Selecting a field highlights its bytes. Readable in light and dark palettes.
class TracePanel : public QWidget
{
    Q_OBJECT
public:
    static constexpr int kMaxRecords = 5000;

    explicit TracePanel(QWidget *parent = nullptr);
    ~TracePanel() override;

    /// Connect to PollWorker::framesReady.
    void addFrames(const QList<mb::FrameRecord> &frames);
    void clear();
    /// 0 or 1, the register numbering; what is shown is updated.
    void setAddressBase(int base);
    /// The tag selected in the tag table, for the "Selected tag" filter.
    void setSelectedTag(const std::optional<Tag> &tag);

    /// Records kept (whatever the filter shows), oldest first.
    QList<FrameRecord> records() const;
    /// The text the Save button writes.
    QString text() const;

private:
    friend class ::TstTracePanel;
    bool event(QEvent *event) override;
    /// Test seam: asks for the file name; empty = cancelled. Default: QFileDialog.
    std::function<QString()> m_askFileName;

    // Implementation-defined; the private section may change freely.
    struct Private;
    std::unique_ptr<Private> d;
};

} // namespace mb
