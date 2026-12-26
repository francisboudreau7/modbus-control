#include "TracePanel.h"

#include <QAbstractTableModel>
#include <QComboBox>
#include <QDate>
#include <QDir>
#include <QEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QItemSelectionModel>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QSaveFile>
#include <QScrollBar>
#include <QSettings>
#include <QSplitter>
#include <QStandardPaths>
#include <QTableView>
#include <QTableWidget>
#include <QTextBlock>
#include <QTextEdit>
#include <QVBoxLayout>

#include <algorithm>
#include <deque>

namespace mb {

namespace {

const QString kDirKey = QStringLiteral("export/traceDir");

/// Items of the filter combo box, in this order.
enum Filter { AllFilter, ErrorsFilter, WritesFilter, NoPollingFilter, TagFilter };

/// Columns of the exchange list.
enum Column { TimeColumn, OriginColumn, SummaryColumn, RequestColumn, ReplyColumn, MsColumn, ColumnCount };

/// Where the bytes of a field table row are (item data of its first cell).
enum FieldRole { FrameRole = Qt::UserRole, OffsetRole, LengthRole };
enum FrameIndex { RequestFrame, ReplyFrame };

QString timeText(const FrameRecord &record)
{
    return record.sentAt.toString(QStringLiteral("hh:mm:ss.zzz"));
}

/// Background of the field number `index`: pale on a light theme, deep on a dark one, so that the
/// text colour of the palette stays readable on it.
QColor fieldColor(int index, const QPalette &palette)
{
    static constexpr int kHues[] = {210, 40, 130, 300, 0, 175, 265, 75};
    const bool dark = palette.color(QPalette::Base).lightness() < 128;
    return QColor::fromHsl(kHues[index % std::size(kHues)], dark ? 110 : 170, dark ? 64 : 216);
}

/// Text colour of failed exchanges, readable on the palette's base colour.
QColor failureColor(const QPalette &palette)
{
    return palette.color(QPalette::Base).lightness() < 128 ? QColor(0xef, 0x9a, 0x9a)
                                                           : QColor(0xc6, 0x28, 0x28);
}

/// Consolas where there is one: clearer than the default fixed font of Windows.
QFont fixedFont(const QFont &base)
{
    QFont font = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    font.setFamilies({QStringLiteral("Consolas"), font.family()});
    font.setPointSizeF(base.pointSizeF() > 0 ? base.pointSizeF() : font.pointSizeF());
    return font;
}

/// The records kept and the rows the filter shows. Records have consecutive serial numbers, so a
/// row and the selection can be followed while old records are dropped.
class TraceModel : public QAbstractTableModel
{
public:
    /// `view` gives the palette.
    explicit TraceModel(QWidget *view) : QAbstractTableModel(view), m_view(view) {}

    int rowCount(const QModelIndex &parent = {}) const override
    {
        return parent.isValid() ? 0 : int(m_visible.size());
    }
    int columnCount(const QModelIndex &parent = {}) const override
    {
        return parent.isValid() ? 0 : ColumnCount;
    }

    QVariant headerData(int section, Qt::Orientation orientation, int role) const override
    {
        if (orientation != Qt::Horizontal || role != Qt::DisplayRole)
            return {};
        switch (section) {
        case TimeColumn: return TracePanel::tr("Time");
        case OriginColumn: return TracePanel::tr("Origin");
        case SummaryColumn: return TracePanel::tr("Summary");
        case RequestColumn: return TracePanel::tr("Request");
        case ReplyColumn: return TracePanel::tr("Reply");
        case MsColumn: return TracePanel::tr("ms", "reply time in milliseconds, column title");
        default: return {};
        }
    }

    /// Texts are made here, when a cell is shown, not when the record arrives.
    QVariant data(const QModelIndex &index, int role) const override
    {
        if (!index.isValid() || index.row() >= rowCount())
            return {};
        const FrameRecord &record = at(index.row());
        if (role == Qt::ForegroundRole)
            return record.result.ok() ? QVariant() : QVariant(failureColor(m_view->palette()));
        if (role == Qt::TextAlignmentRole && index.column() == MsColumn)
            return QVariant::fromValue(Qt::Alignment(Qt::AlignRight | Qt::AlignVCenter));
        if (role == Qt::ToolTipRole && index.column() == SummaryColumn)
            return frameSummary(record, m_base);
        if (role != Qt::DisplayRole)
            return {};
        switch (index.column()) {
        case TimeColumn: return timeText(record);
        case OriginColumn: return toString(record.origin);
        case SummaryColumn: return frameSummary(record, m_base);
        case RequestColumn: return hexText(record.request);
        case ReplyColumn:
            return record.reply.isEmpty() ? QStringLiteral("-") : hexText(record.reply);
        case MsColumn:
            return record.replyMs < 0 ? QStringLiteral("-") : QString::number(record.replyMs, 'f', 1);
        default: return {};
        }
    }

    void append(const QList<FrameRecord> &frames)
    {
        const qsizetype skipped = std::max<qsizetype>(0, frames.size() - TracePanel::kMaxRecords);
        const qsizetype total = qsizetype(m_records.size()) + frames.size() - skipped;
        const qsizetype drop = std::max<qsizetype>(0, total - TracePanel::kMaxRecords);
        dropOldest(drop);
        m_dropped += drop + skipped;

        QList<quint64> added;
        for (qsizetype i = skipped; i < frames.size(); ++i) {
            if (accepts(frames.at(i)))
                added.append(m_first + m_records.size());
            m_records.push_back(frames.at(i));
        }
        if (added.isEmpty())
            return;
        beginInsertRows({}, rowCount(), rowCount() + int(added.size()) - 1);
        m_visible.insert(m_visible.end(), added.cbegin(), added.cend());
        endInsertRows();
    }

    void clear()
    {
        beginResetModel();
        m_first += m_records.size();
        m_records.clear();
        m_visible.clear();
        m_dropped = 0;
        endResetModel();
    }

    Filter filter() const { return m_filter; }
    void setFilter(Filter filter)
    {
        m_filter = filter;
        refilter();
    }

    void setTag(const std::optional<Tag> &tag)
    {
        const bool same = m_tag.has_value() == tag.has_value()
                          && (!tag
                              || (m_tag->area == tag->area && m_tag->address == tag->address
                                  && registerCount(m_tag->type) == registerCount(tag->type)));
        m_tag = tag;
        if (!same && m_filter == TagFilter)
            refilter();
    }

    int addressBase() const { return m_base; }
    void setAddressBase(int base)
    {
        m_base = base;
        if (rowCount() > 0)
            emit dataChanged(index(0, SummaryColumn), index(rowCount() - 1, SummaryColumn));
    }

    qsizetype size() const { return qsizetype(m_records.size()); }
    qint64 dropped() const { return m_dropped; }
    QList<FrameRecord> records() const { return {m_records.cbegin(), m_records.cend()}; }
    const FrameRecord &at(int row) const { return m_records[m_visible[row] - m_first]; }
    quint64 serialAt(int row) const { return m_visible[row]; }

    /// -1 when the record was dropped or the filter hides it.
    int rowOf(quint64 serial) const
    {
        const auto it = std::lower_bound(m_visible.cbegin(), m_visible.cend(), serial);
        return it != m_visible.cend() && *it == serial ? int(it - m_visible.cbegin()) : -1;
    }

private:
    bool accepts(const FrameRecord &record) const
    {
        switch (m_filter) {
        case AllFilter: return true;
        case ErrorsFilter: return !record.result.ok();
        case WritesFilter: return isWriteRequest(record);
        case NoPollingFilter: return record.origin != FrameOrigin::Poll;
        case TagFilter:
            return m_tag && touches(record, m_tag->area, m_tag->address, registerCount(m_tag->type));
        }
        return true;
    }

    void dropOldest(qsizetype count)
    {
        if (count <= 0)
            return;
        const auto end = std::lower_bound(m_visible.begin(), m_visible.end(), m_first + count);
        const int rows = int(end - m_visible.begin());
        if (rows > 0)
            beginRemoveRows({}, 0, rows - 1);
        m_visible.erase(m_visible.begin(), end);
        m_records.erase(m_records.begin(), m_records.begin() + count);
        m_first += count;
        if (rows > 0)
            endRemoveRows();
    }

    void refilter()
    {
        beginResetModel();
        m_visible.clear();
        for (std::size_t i = 0; i < m_records.size(); ++i) {
            if (accepts(m_records[i]))
                m_visible.push_back(m_first + i);
        }
        endResetModel();
    }

    const QWidget *m_view;
    std::deque<FrameRecord> m_records;
    std::deque<quint64> m_visible; ///< serial numbers of the rows shown, ascending
    quint64 m_first = 0;           ///< serial number of m_records.front()
    qint64 m_dropped = 0;
    Filter m_filter = AllFilter;
    std::optional<Tag> m_tag;
    int m_base = 0;
};

} // namespace

struct TracePanel::Private {
    TracePanel *q = nullptr;
    TraceModel *model = nullptr;
    QTableView *table = nullptr;
    QComboBox *filter = nullptr;
    QPushButton *pause = nullptr;
    QLabel *status = nullptr;
    QLabel *detail = nullptr;
    QTextEdit *bytes = nullptr;
    QTableWidget *fields = nullptr;

    std::optional<quint64> selected; ///< serial number of the exchange whose details are shown
    qint64 notShown = 0;             ///< arrived while paused
    bool follow = true;              ///< scrolled to the bottom: new rows are followed
    bool updating = false;           ///< the model changes: scrolling and selection are not the user's
    int bytesPrefix = 0;             ///< characters before the first byte of a line of the bytes view

    /// Runs a change of the model, then puts the scroll position and the selection back.
    template<typename Change>
    void update(Change change)
    {
        QScrollBar *bar = table->verticalScrollBar();
        const int position = bar->value();
        const qint64 droppedBefore = model->dropped();
        const int rowsBefore = model->rowCount();
        const std::optional<quint64> top =
            position >= 0 && position < rowsBefore ? std::optional(model->serialAt(position))
                                                   : std::nullopt;
        updating = true;
        change();
        syncSelection();
        if (follow) {
            if (table->isVisible())
                table->scrollToBottom();
        } else if (top) {
            // Keep the same exchanges in view when rows above them are dropped.
            const int row = model->rowOf(*top);
            const qint64 removed = model->dropped() - droppedBefore;
            bar->setValue(row >= 0 ? row : int(std::max<qint64>(0, position - removed)));
        }
        updating = false;
        updateStatus();
    }

    void syncSelection()
    {
        QItemSelectionModel *selection = table->selectionModel();
        const int row = selected ? model->rowOf(*selected) : -1;
        if (row < 0) {
            selection->clear();
            if (selected) {
                selected.reset();
                showDetails();
            }
        } else if (!selection->isRowSelected(row)) {
            selection->setCurrentIndex(model->index(row, 0), QItemSelectionModel::ClearAndSelect
                                                                 | QItemSelectionModel::Rows);
        }
    }

    /// The user selected or deselected a row.
    void selectionChanged()
    {
        if (updating)
            return;
        const QModelIndexList rows = table->selectionModel()->selectedRows();
        const std::optional<quint64> serial =
            rows.isEmpty() ? std::nullopt : std::optional(model->serialAt(rows.first().row()));
        if (serial == selected)
            return;
        selected = serial;
        showDetails();
    }

    void updateStatus()
    {
        QString text;
        if (pause->isChecked()) {
            text = TracePanel::tr("Paused · %n not shown", nullptr, int(notShown));
        } else {
            text = TracePanel::tr("%n exchange(s)", nullptr, int(model->size()));
            if (model->dropped() > 0)
                text += QStringLiteral(" · ") + TracePanel::tr("older ones dropped");
        }
        if (model->filter() != AllFilter)
            text += QStringLiteral(" · ") + TracePanel::tr("%n shown", nullptr, model->rowCount());
        status->setText(text);
    }

    void showDetails()
    {
        const int row = selected ? model->rowOf(*selected) : -1;
        bytes->setExtraSelections({});
        bytes->clear();
        fields->setRowCount(0);
        if (row < 0) {
            detail->setText(TracePanel::tr("Select an exchange to see its bytes."));
            return;
        }
        const FrameRecord &record = model->at(row);
        const int base = model->addressBase();
        detail->setText(QStringLiteral("%1 · %2").arg(timeText(record), frameSummary(record, base)));

        const QList<FrameField> request = decodeFrame(record.request, false, {}, base);
        const QList<FrameField> reply =
            record.reply.isEmpty() ? QList<FrameField>()
                                   : decodeFrame(record.reply, true, record.request, base);

        const QString requestTitle = TracePanel::tr("Request");
        const QString replyTitle = TracePanel::tr("Reply");
        bytesPrefix = int(std::max(requestTitle.size(), replyTitle.size())) + 2;

        QTextCursor cursor(bytes->document());
        const auto writeLine = [&](const QString &title, const QByteArray &frame,
                                   const QList<FrameField> &frameFields) {
            cursor.insertText(title.leftJustified(bytesPrefix), QTextCharFormat());
            if (frame.isEmpty()) {
                cursor.insertText(TracePanel::tr("no reply"), QTextCharFormat());
                return;
            }
            const int start = cursor.position();
            cursor.insertText(hexText(frame), QTextCharFormat());
            const int end = cursor.position();
            for (int i = 0; i < frameFields.size(); ++i) {
                const FrameField &field = frameFields.at(i);
                QTextCharFormat format;
                format.setBackground(fieldColor(i, q->palette()));
                format.setForeground(q->palette().color(QPalette::Text));
                cursor.setPosition(start + field.offset * 3);
                cursor.setPosition(start + (field.offset + field.length) * 3 - 1,
                                   QTextCursor::KeepAnchor);
                cursor.setCharFormat(format);
            }
            cursor.setPosition(end);
        };
        writeLine(requestTitle, record.request, request);
        cursor.insertBlock();
        writeLine(replyTitle, record.reply, reply);

        addFrameRows(RequestFrame, TracePanel::tr("Request"), record.request, request);
        addFrameRows(ReplyFrame,
                     record.reply.isEmpty() ? TracePanel::tr("Reply: no reply")
                                            : TracePanel::tr("Reply"),
                     record.reply, reply);
    }

    /// A title row, then one row per field.
    void addFrameRows(FrameIndex frame, const QString &title, const QByteArray &frameBytes,
                      const QList<FrameField> &frameFields)
    {
        int row = fields->rowCount();
        fields->insertRow(row);
        auto *head = new QTableWidgetItem(title);
        head->setFlags(Qt::ItemIsEnabled);
        QFont bold = fields->font();
        bold.setBold(true);
        head->setFont(bold);
        fields->setItem(row, 0, head);
        fields->setSpan(row, 0, 1, fields->columnCount());

        const QFont fixed = fixedFont(fields->font());
        for (int i = 0; i < frameFields.size(); ++i) {
            const FrameField &field = frameFields.at(i);
            row = fields->rowCount();
            fields->insertRow(row);
            auto *hex = new QTableWidgetItem(hexText(frameBytes.mid(field.offset, field.length)));
            hex->setFont(fixed);
            hex->setBackground(fieldColor(i, q->palette()));
            hex->setForeground(q->palette().color(QPalette::Text));
            hex->setData(FrameRole, int(frame));
            hex->setData(OffsetRole, field.offset);
            hex->setData(LengthRole, field.length);
            fields->setItem(row, 0, hex);
            fields->setItem(row, 1, new QTableWidgetItem(field.name));
            auto *value = new QTableWidgetItem(field.value);
            value->setToolTip(field.value);
            fields->setItem(row, 2, value);
        }
    }

    /// Marks the bytes of the selected field in the bytes view.
    void highlightField()
    {
        QList<QTextEdit::ExtraSelection> marks;
        const QList<QTableWidgetItem *> items = fields->selectedItems();
        const QTableWidgetItem *first = items.isEmpty() ? nullptr : fields->item(items.first()->row(), 0);
        if (first && first->data(FrameRole).isValid()) {
            const QTextBlock line =
                bytes->document()->findBlockByNumber(first->data(FrameRole).toInt());
            const int start = line.position() + bytesPrefix + first->data(OffsetRole).toInt() * 3;
            QTextEdit::ExtraSelection mark;
            mark.cursor = QTextCursor(bytes->document());
            mark.cursor.setPosition(start);
            mark.cursor.setPosition(start + first->data(LengthRole).toInt() * 3 - 1,
                                    QTextCursor::KeepAnchor);
            mark.format.setBackground(q->palette().color(QPalette::Highlight));
            mark.format.setForeground(q->palette().color(QPalette::HighlightedText));
            marks.append(mark);
            QTextCursor visible(bytes->document());
            visible.setPosition(start);
            bytes->setTextCursor(visible);
            bytes->ensureCursorVisible();
        }
        bytes->setExtraSelections(marks);
    }

    /// Colours again after a theme change, or texts after a change of the register numbering,
    /// keeping the selected field.
    void refreshDetails()
    {
        const int field = fields->selectionModel()->hasSelection() ? fields->currentRow() : -1;
        showDetails();
        if (field >= 0 && field < fields->rowCount())
            fields->selectRow(field);
    }

    void save()
    {
        const QString path = q->m_askFileName();
        if (path.isEmpty())
            return;
        QSettings().setValue(kDirKey, QFileInfo(path).absolutePath());

        QSaveFile file(path);
        const QByteArray content = q->text().toUtf8();
        if (!file.open(QIODevice::WriteOnly | QIODevice::Text) || file.write(content) != content.size()
            || !file.commit()) {
            QMessageBox::warning(q, TracePanel::tr("Save communication"),
                                 TracePanel::tr("Could not write \"%1\":\n%2").arg(path, file.errorString()));
        }
    }
};

TracePanel::TracePanel(QWidget *parent) : QWidget(parent), d(std::make_unique<Private>())
{
    d->q = this;
    d->model = new TraceModel(this);

    d->filter = new QComboBox(this);
    d->filter->setObjectName(QStringLiteral("filterCombo"));
    d->filter->addItems({tr("All"), tr("Errors only"), tr("Writes only"), tr("Without polling"),
                         tr("Selected tag")});
    d->filter->setToolTip(tr("\"Selected tag\" shows the exchanges that read or write the "
                             "registers of the tag selected in the tag table."));
    d->pause = new QPushButton(tr("Pause"), this);
    d->pause->setObjectName(QStringLiteral("pauseButton"));
    d->pause->setCheckable(true);
    auto *clearButton = new QPushButton(tr("Clear"), this);
    clearButton->setObjectName(QStringLiteral("clearButton"));
    auto *saveButton = new QPushButton(tr("Save..."), this);
    saveButton->setObjectName(QStringLiteral("saveButton"));
    d->status = new QLabel(this);
    d->status->setObjectName(QStringLiteral("statusLabel"));

    d->table = new QTableView(this);
    d->table->setObjectName(QStringLiteral("traceTable"));
    d->table->setModel(d->model);
    d->table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    d->table->setSelectionBehavior(QAbstractItemView::SelectRows);
    d->table->setSelectionMode(QAbstractItemView::SingleSelection);
    d->table->setSortingEnabled(false);
    d->table->setWordWrap(false);
    d->table->setVerticalScrollMode(QAbstractItemView::ScrollPerItem);
    d->table->verticalHeader()->setVisible(false);
    d->table->verticalHeader()->setSectionResizeMode(QHeaderView::Fixed);
    d->table->verticalHeader()->setDefaultSectionSize(d->table->fontMetrics().height() + 6);
    d->table->horizontalHeader()->setHighlightSections(false);
    // Fixed starting widths: sizing to the contents would cost too much on every batch.
    const QFontMetrics metrics = d->table->fontMetrics();
    const auto width = [&metrics](const QString &sample) {
        return metrics.horizontalAdvance(sample) + 16;
    };
    d->table->setColumnWidth(TimeColumn, width(QStringLiteral("00:00:00.000")));
    d->table->setColumnWidth(OriginColumn, width(QStringLiteral("Exploration")));
    d->table->setColumnWidth(SummaryColumn, width(QStringLiteral("FC03 read HR 100-109 · exception 02: illegal")));
    // Room for a request of 12 bytes and a reply of 13.
    const QString twelveBytes = QStringLiteral("DD ").repeated(12);
    d->table->setColumnWidth(RequestColumn, width(twelveBytes));
    d->table->setColumnWidth(ReplyColumn, width(twelveBytes + QStringLiteral("DD")));
    d->table->setColumnWidth(MsColumn, width(QStringLiteral("10000.0")));

    d->detail = new QLabel(this);
    d->detail->setObjectName(QStringLiteral("detailLabel"));
    d->detail->setTextFormat(Qt::PlainText);
    d->detail->setWordWrap(true);
    d->detail->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    d->detail->setMinimumHeight(2 * d->detail->fontMetrics().lineSpacing());
    d->detail->setTextInteractionFlags(Qt::TextSelectableByMouse);

    d->bytes = new QTextEdit(this);
    d->bytes->setObjectName(QStringLiteral("bytesView"));
    d->bytes->setReadOnly(true);
    d->bytes->setUndoRedoEnabled(false);
    d->bytes->setFont(fixedFont(d->bytes->font()));
    d->bytes->setMinimumHeight(2 * d->bytes->fontMetrics().lineSpacing() + 12);

    d->fields = new QTableWidget(0, 3, this);
    d->fields->setObjectName(QStringLiteral("fieldTable"));
    d->fields->setHorizontalHeaderLabels({tr("Bytes"), tr("Name"), tr("Value")});
    d->fields->setEditTriggers(QAbstractItemView::NoEditTriggers);
    d->fields->setSelectionBehavior(QAbstractItemView::SelectRows);
    d->fields->setSelectionMode(QAbstractItemView::SingleSelection);
    d->fields->setWordWrap(false);
    d->fields->verticalHeader()->setVisible(false);
    d->fields->verticalHeader()->setDefaultSectionSize(d->fields->fontMetrics().height() + 4);
    d->fields->horizontalHeader()->setHighlightSections(false);
    d->fields->horizontalHeader()->setStretchLastSection(true);
    d->fields->setColumnWidth(0, width(QStringLiteral("00 00 00 00")));
    d->fields->setColumnWidth(1, width(QStringLiteral("Transaction..")));

    auto *detailSplitter = new QSplitter(Qt::Vertical);
    detailSplitter->addWidget(d->bytes);
    detailSplitter->addWidget(d->fields);
    detailSplitter->setStretchFactor(0, 1);
    detailSplitter->setStretchFactor(1, 3);
    detailSplitter->setChildrenCollapsible(false);
    auto *details = new QWidget;
    auto *detailLayout = new QVBoxLayout(details);
    detailLayout->setContentsMargins(0, 0, 0, 0);
    detailLayout->addWidget(d->detail);
    detailLayout->addWidget(detailSplitter, 1);

    auto *splitter = new QSplitter(Qt::Horizontal, this);
    splitter->addWidget(d->table);
    splitter->addWidget(details);
    splitter->setStretchFactor(0, 3);
    splitter->setStretchFactor(1, 2);
    splitter->setSizes({600, 400});

    auto *bar = new QHBoxLayout;
    bar->addWidget(new QLabel(tr("Show:"), this));
    bar->addWidget(d->filter);
    bar->addWidget(d->pause);
    bar->addWidget(clearButton);
    bar->addWidget(saveButton);
    bar->addSpacing(8);
    bar->addWidget(d->status, 1);
    auto *layout = new QVBoxLayout(this);
    layout->addLayout(bar);
    layout->addWidget(splitter, 1);

    QScrollBar *scroll = d->table->verticalScrollBar();
    connect(scroll, &QScrollBar::valueChanged, this, [this, scroll](int value) {
        if (!d->updating)
            d->follow = value >= scroll->maximum();
    });
    connect(scroll, &QScrollBar::rangeChanged, this, [this, scroll](int, int maximum) {
        if (d->follow && !d->updating)
            scroll->setValue(maximum);
    });
    connect(d->table->selectionModel(), &QItemSelectionModel::selectionChanged, this,
            [this] { d->selectionChanged(); });
    connect(d->fields, &QTableWidget::itemSelectionChanged, this, [this] { d->highlightField(); });
    connect(d->filter, &QComboBox::currentIndexChanged, this, [this](int index) {
        d->update([this, index] { d->model->setFilter(Filter(index)); });
        const int row = d->selected ? d->model->rowOf(*d->selected) : -1;
        if (!d->follow && row >= 0)
            d->table->scrollTo(d->model->index(row, 0));
    });
    connect(d->pause, &QPushButton::toggled, this, [this] {
        d->notShown = 0;
        d->updateStatus();
    });
    connect(clearButton, &QPushButton::clicked, this, &TracePanel::clear);
    connect(saveButton, &QPushButton::clicked, this, [this] { d->save(); });

    m_askFileName = [this] {
        QString dir = QSettings().value(kDirKey).toString();
        if (dir.isEmpty() || !QFileInfo(dir).isDir())
            dir = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
        const QString name = QStringLiteral("communication-%1.txt")
                                 .arg(QDate::currentDate().toString(Qt::ISODate));
        return QFileDialog::getSaveFileName(this, tr("Save communication"), QDir(dir).filePath(name),
                                            tr("Text files (*.txt)") + QStringLiteral(";;")
                                                + tr("All files (*)"));
    };

    d->updateStatus();
    d->showDetails();
}

TracePanel::~TracePanel()
{
    // The children outlive d; their last signals must not reach it.
    d->table->selectionModel()->disconnect(this);
    d->table->verticalScrollBar()->disconnect(this);
    d->fields->disconnect(this);
}

void TracePanel::addFrames(const QList<FrameRecord> &frames)
{
    if (frames.isEmpty())
        return;
    if (d->pause->isChecked()) {
        d->notShown += frames.size();
        d->updateStatus();
        return;
    }
    d->update([this, &frames] { d->model->append(frames); });
}

void TracePanel::clear()
{
    d->notShown = 0;
    d->follow = true;
    d->update([this] { d->model->clear(); });
}

void TracePanel::setAddressBase(int base)
{
    if (base == d->model->addressBase())
        return;
    d->model->setAddressBase(base);
    d->refreshDetails();
}

void TracePanel::setSelectedTag(const std::optional<Tag> &tag)
{
    d->update([this, &tag] { d->model->setTag(tag); });
}

QList<FrameRecord> TracePanel::records() const
{
    return d->model->records();
}

QString TracePanel::text() const
{
    QString text = tr("Modbus communication, %1").arg(QDate::currentDate().toString(Qt::ISODate))
                   + QStringLiteral("\n\n");
    for (int row = 0; row < d->model->rowCount(); ++row) {
        const FrameRecord &record = d->model->at(row);
        text += QStringLiteral("%1  %2  %3\n  > %4\n  < %5\n")
                    .arg(timeText(record), toString(record.origin),
                         frameSummary(record, d->model->addressBase()), hexText(record.request),
                         record.reply.isEmpty() ? QStringLiteral("-") : hexText(record.reply));
    }
    return text;
}

bool TracePanel::event(QEvent *event)
{
    const bool handled = QWidget::event(event);
    if (!d || !d->fields) // events during construction
        return handled;
    if (event->type() == QEvent::Show && d->follow)
        d->table->scrollToBottom(); // rows may have arrived while hidden
    else if (event->type() == QEvent::PaletteChange)
        d->refreshDetails();
    return handled;
}

} // namespace mb
