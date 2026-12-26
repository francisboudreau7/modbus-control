#include "RegisterExplorer.h"

#include "NumberText.h"
#include "TagCodec.h"

#include <QAbstractTableModel>
#include <QClipboard>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialogButtonBox>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QItemSelectionModel>
#include <QLabel>
#include <QLineEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QShortcut>
#include <QSpinBox>
#include <QTableView>
#include <QVBoxLayout>

#include <algorithm>
#include <optional>

namespace mb {

namespace {

constexpr int kStartCount = 100;
constexpr int kStartBudget = 500;
constexpr int kMaxBudget = 10000;
constexpr int kZeroRun = 8;   ///< this many registers reading 0 in a row are pointed out
constexpr int kShownRuns = 5; ///< zero runs named in the summary

/// Columns of the result table; bit areas have the first two only (ValueColumn = "State").
enum Column { AddressColumn, ValueColumn, SignedColumn, HexColumn, BinaryColumn, WideColumn, ColumnCount };

bool isReadable(const ScanCell &cell)
{
    return cell.state == ScanCell::State::Value || cell.state == ScanCell::State::PairOnly;
}

/// The meaning of an exception code: the texts of the connection's error messages (same
/// translation context), starting with a lower case letter.
QString exceptionText(int code)
{
    QString text;
    switch (code) {
    case 1: text = QCoreApplication::translate("mb::ModbusConnection", "Illegal function"); break;
    case 2: text = QCoreApplication::translate("mb::ModbusConnection", "Illegal data address"); break;
    case 3: text = QCoreApplication::translate("mb::ModbusConnection", "Illegal data value"); break;
    case 4: text = QCoreApplication::translate("mb::ModbusConnection", "Slave device or server failure"); break;
    case 5: text = QCoreApplication::translate("mb::ModbusConnection", "Acknowledge"); break;
    case 6: text = QCoreApplication::translate("mb::ModbusConnection", "Slave device or server is busy"); break;
    case 7: text = QCoreApplication::translate("mb::ModbusConnection", "Negative acknowledge"); break;
    case 8: text = QCoreApplication::translate("mb::ModbusConnection", "Memory parity error"); break;
    case 10: text = QCoreApplication::translate("mb::ModbusConnection", "Gateway path unavailable"); break;
    case 11: text = QCoreApplication::translate("mb::ModbusConnection", "Target device failed to respond"); break;
    default: return QCoreApplication::translate("mb::Frame", "unknown exception code");
    }
    if (!text.isEmpty())
        text[0] = text.at(0).toLower();
    return text;
}

/// Why an address has no value.
QString reasonText(const ScanCell &cell)
{
    switch (cell.state) {
    case ScanCell::State::Refused:
        if (cell.exceptionCode == 0)
            return RegisterExplorer::tr("refused");
        return RegisterExplorer::tr("refused (%1 %2)")
            .arg(cell.exceptionCode, 2, 10, QLatin1Char('0'))
            .arg(exceptionText(cell.exceptionCode));
    case ScanCell::State::NoReply: return RegisterExplorer::tr("no reply");
    case ScanCell::State::NotTried:
        if (cell.exceptionCode == 0)
            return RegisterExplorer::tr("not tried");
        //: the address was not asked for on its own; %1 %2 = exception code and its meaning
        return RegisterExplorer::tr("not tried alone (its group was refused: %1 %2)")
            .arg(cell.exceptionCode, 2, 10, QLatin1Char('0'))
            .arg(exceptionText(cell.exceptionCode));
    default: return {};
    }
}

/// Background of a row: pale on a light theme, deep on a dark one, so that the text colour of the
/// palette stays readable on it.
QColor stateColor(ScanCell::State state, const QPalette &palette)
{
    const bool dark = palette.color(QPalette::Base).lightness() < 128;
    const auto tint = [dark](int hue) {
        return QColor::fromHsl(hue, dark ? 100 : 170, dark ? 52 : 218);
    };
    switch (state) {
    case ScanCell::State::Value: return tint(120);
    case ScanCell::State::PairOnly: return tint(210);
    case ScanCell::State::Refused: return tint(0);
    case ScanCell::State::NoReply: return tint(38);
    case ScanCell::State::NotTried: break;
    }
    return QColor::fromHsl(0, 0, dark ? 66 : 222);
}

QString binaryText(quint16 value)
{
    QString text = QString::number(value, 2).rightJustified(16, QLatin1Char('0'));
    for (const int at : {12, 8, 4})
        text.insert(at, QLatin1Char(' '));
    return text;
}

QString hexWordText(quint16 value)
{
    return QStringLiteral("0x") + QString::number(value, 16).rightJustified(4, QLatin1Char('0')).toUpper();
}

/// Consolas where there is one, in the size of the surrounding text.
QFont fixedFont(const QFont &base)
{
    QFont font = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    font.setFamilies({QStringLiteral("Consolas"), font.family()});
    font.setPointSizeF(base.pointSizeF() > 0 ? base.pointSizeF() : font.pointSizeF());
    return font;
}

/// Holds the last scan; the texts are made when a cell is shown.
class ScanModel : public QAbstractTableModel
{
public:
    /// `view` gives the palette and the font.
    explicit ScanModel(QWidget *view) : QAbstractTableModel(view), m_view(view) {}

    int rowCount(const QModelIndex &parent = {}) const override
    {
        return parent.isValid() ? 0 : int(m_result.cells.size());
    }
    int columnCount(const QModelIndex &parent = {}) const override
    {
        if (parent.isValid())
            return 0;
        return isBitArea(m_result.area) ? 2 : int(ColumnCount);
    }

    QVariant headerData(int section, Qt::Orientation orientation, int role) const override
    {
        if (orientation != Qt::Horizontal || role != Qt::DisplayRole)
            return {};
        switch (section) {
        case AddressColumn: return RegisterExplorer::tr("Address");
        case ValueColumn:
            return isBitArea(m_result.area) ? RegisterExplorer::tr("State")
                                            : RegisterExplorer::tr("Unsigned");
        case SignedColumn: return RegisterExplorer::tr("Signed");
        case HexColumn: return RegisterExplorer::tr("Hex");
        case BinaryColumn: return RegisterExplorer::tr("Binary");
        case WideColumn: return RegisterExplorer::tr("32-bit");
        default: return {};
        }
    }

    QVariant data(const QModelIndex &index, int role) const override
    {
        if (!index.isValid() || index.row() >= rowCount())
            return {};
        const ScanCell &cell = m_result.cells.at(index.row());
        switch (role) {
        case Qt::BackgroundRole: return stateColor(cell.state, m_view->palette());
        case Qt::ForegroundRole: return m_view->palette().color(QPalette::Text);
        case Qt::ToolTipRole:
            if (cell.state == ScanCell::State::PairOnly)
                return RegisterExplorer::tr("Readable only together with its neighbour, as a 32-bit value");
            return {};
        case Qt::FontRole:
            if (index.column() == HexColumn || index.column() == BinaryColumn)
                return fixedFont(m_view->font());
            return {};
        case Qt::TextAlignmentRole: {
            const bool number = isReadable(cell) && !isBitArea(m_result.area)
                                && (index.column() == ValueColumn || index.column() == SignedColumn
                                    || index.column() == WideColumn);
            return QVariant::fromValue(
                Qt::Alignment((number ? Qt::AlignRight : Qt::AlignLeft) | Qt::AlignVCenter));
        }
        case Qt::DisplayRole: return text(index.row(), index.column());
        default: return {};
        }
    }

    QString text(int row, int column) const
    {
        const ScanCell &cell = m_result.cells.at(row);
        if (column == AddressColumn)
            return addressText(row);
        if (!isReadable(cell))
            return column == ValueColumn ? reasonText(cell) : QString();
        switch (column) {
        case ValueColumn:
            return isBitArea(m_result.area) ? bitText(cell.value) : QString::number(cell.value);
        case SignedColumn: return QString::number(qint16(cell.value));
        case HexColumn: return hexWordText(cell.value);
        case BinaryColumn: return binaryText(cell.value);
        case WideColumn: return wideText(row);
        default: return {};
        }
    }

    /// "HR 100" for the row (not checked against the table's size).
    QString addressText(int row) const
    {
        return areaPrefix(m_result.area) + QLatin1Char(' ') + QString::number(number(row));
    }
    /// The register number as shown.
    int number(int row) const { return int(m_result.start) + row + m_base; }

    const ScanResult &result() const { return m_result; }
    void setResult(const ScanResult &result)
    {
        beginResetModel();
        m_result = result;
        endResetModel();
    }
    void setAddressBase(int base)
    {
        m_base = base;
        if (rowCount() > 0)
            emit dataChanged(index(0, AddressColumn), index(rowCount() - 1, AddressColumn));
    }
    void setWide(ValueType type, ByteOrder order)
    {
        m_type = type;
        m_order = order;
        if (rowCount() > 0 && columnCount() > WideColumn)
            emit dataChanged(index(0, WideColumn), index(rowCount() - 1, WideColumn));
    }

private:
    /// The 32-bit value of this register and the next one; empty without both.
    QString wideText(int row) const
    {
        if (row + 1 >= rowCount() || !isReadable(m_result.cells.at(row + 1)))
            return {};
        Tag tag;
        tag.type = m_type;
        tag.byteOrder = m_order;
        const double value = decodeValue(
            tag, combineRegisters(tag, m_result.cells.at(row).value, m_result.cells.at(row + 1).value));
        if (m_type == ValueType::Float32)
            return numberText(value, 7);
        return QString::number(qint64(value));
    }

    const QWidget *m_view;
    ScanResult m_result;
    ValueType m_type = ValueType::Float32;
    ByteOrder m_order = ByteOrder::ABCD;
    int m_base = 0;
};

} // namespace

struct RegisterExplorer::Private {
    RegisterExplorer *q = nullptr;
    ScanModel *model = nullptr;
    QComboBox *area = nullptr;
    QLineEdit *start = nullptr;
    QSpinBox *count = nullptr;
    QSpinBox *budget = nullptr;
    QPushButton *read = nullptr;
    QPushButton *stop = nullptr;
    QProgressBar *progress = nullptr;
    QLabel *range = nullptr;
    QLabel *wideLabel = nullptr;
    QComboBox *wideType = nullptr;
    QComboBox *wideOrder = nullptr;
    QTableView *table = nullptr;
    QLabel *summary = nullptr;
    QPushButton *createTag = nullptr;
    QPushButton *copy = nullptr;

    bool connected = false;
    bool running = false;
    bool hasResult = false;
    bool createAllowed = true;
    QString createReason;
    int base = 0;
    ScanBudget lastBudget; ///< of the scan running or shown, to tell why it ended

    Area currentArea() const { return Area(area->currentData().toInt()); }

    /// The protocol address typed in startEdit; empty when it is not a number.
    std::optional<qint64> startAddress() const
    {
        bool ok = false;
        const qint64 shown = start->text().trimmed().toLongLong(&ok);
        if (!ok)
            return std::nullopt;
        return shown - base;
    }

    /// Why the range can't be read; empty when it can.
    QString rangeProblem() const
    {
        const std::optional<qint64> first = startAddress();
        if (!first || *first < 0 || *first > 65535)
            return tr("The start must be a number from %1 to %2.").arg(base).arg(65535 + base);
        if (*first + count->value() > 65536)
            return tr("The range goes past the last address, %1.").arg(65535 + base);
        return {};
    }

    void updateInputs()
    {
        const QString problem = rangeProblem();
        range->setText(problem);
        range->setVisible(!problem.isEmpty());
        read->setEnabled(connected && !running && problem.isEmpty());
        read->setToolTip(connected ? QString() : tr("Connect to read from the device."));
        stop->setEnabled(running);
        progress->setVisible(running);
        // The 32-bit choices follow the table shown, or the area chosen while there is none.
        const Area shown = hasResult || running ? model->result().area : currentArea();
        const bool wide = !isBitArea(shown);
        wideLabel->setEnabled(wide);
        wideType->setEnabled(wide);
        wideOrder->setEnabled(wide);
    }

    void onAreaChanged()
    {
        count->setMaximum(isBitArea(currentArea()) ? RegisterScan::kMaxBits : RegisterScan::kMaxRegisters);
        updateInputs();
    }

    void startScan()
    {
        if (running || !connected || !rangeProblem().isEmpty())
            return;
        const Area chosen = currentArea();
        const auto first = quint16(*startAddress());
        const int number = count->value();
        running = true;
        hasResult = false;
        lastBudget = ScanBudget{};
        lastBudget.maxRequests = budget->value();
        ScanResult empty;
        empty.area = chosen;
        empty.start = first;
        model->setResult(empty);
        setColumnWidths();
        progress->setRange(0, number);
        progress->setValue(0);
        summary->setText(tr("Reading..."));
        updateInputs();
        emit q->scanRequested(chosen, first, number, lastBudget);
    }

    void finishScan(const ScanResult &result)
    {
        running = false;
        hasResult = true;
        model->setResult(result);
        setColumnWidths();
        updateSummary();
        updateInputs();
    }

    /// From a few sample texts: measuring every one of thousands of rows would be slow.
    void setColumnWidths()
    {
        const QFontMetrics metrics(table->font());
        const QFontMetrics fixed(fixedFont(table->font()));
        const int margin = 24;
        const ScanResult &result = model->result();
        const auto width = [&](int column, const QFontMetrics &m, const QString &sample) {
            const QString header = model->headerData(column, Qt::Horizontal, Qt::DisplayRole).toString();
            return std::max(m.horizontalAdvance(sample), metrics.horizontalAdvance(header)) + margin;
        };
        table->setColumnWidth(AddressColumn,
                              width(AddressColumn, metrics, model->addressText(65535 - result.start)));
        int value = width(ValueColumn, metrics, QStringLiteral("65535"));
        QList<std::pair<ScanCell::State, int>> seen;
        for (const ScanCell &cell : result.cells) {
            const std::pair<ScanCell::State, int> kind{cell.state, cell.exceptionCode};
            if (isReadable(cell) || seen.contains(kind))
                continue;
            seen.append(kind);
            value = std::max(value, metrics.horizontalAdvance(reasonText(cell)) + margin);
        }
        table->setColumnWidth(ValueColumn, value);
        if (model->columnCount() <= WideColumn)
            return;
        table->setColumnWidth(SignedColumn, width(SignedColumn, metrics, QStringLiteral("-32768")));
        table->setColumnWidth(HexColumn, width(HexColumn, fixed, QStringLiteral("0x0000")));
        table->setColumnWidth(BinaryColumn,
                              width(BinaryColumn, fixed, QStringLiteral("0000 0000 0000 0000")));
    }

    QString countsText() const
    {
        const ScanResult &result = model->result();
        int readable = 0, pairs = 0, refused = 0, silent = 0, untried = 0;
        for (const ScanCell &cell : result.cells) {
            switch (cell.state) {
            case ScanCell::State::Value: ++readable; break;
            case ScanCell::State::PairOnly: ++readable; ++pairs; break;
            case ScanCell::State::Refused: ++refused; break;
            case ScanCell::State::NoReply: ++silent; break;
            case ScanCell::State::NotTried: ++untried; break;
            }
        }
        QString ok = tr("%n readable", nullptr, readable);
        if (pairs > 0)
            ok += QStringLiteral(" (%1)").arg(tr("%n only as 32-bit pairs", nullptr, pairs));
        QStringList states{ok};
        if (refused > 0)
            states << tr("%n refused", nullptr, refused);
        if (silent > 0)
            states << tr("%n with no reply", nullptr, silent);
        if (untried > 0)
            states << tr("%n not tried", nullptr, untried);

        QStringList parts{tr("%n address(es)", nullptr, int(result.cells.size())) + QStringLiteral(": ")
                          + states.join(QStringLiteral(", "))};
        parts << tr("%n request(s)", nullptr, result.requests);
        if (result.timeouts > 0)
            parts << tr("%n timeout(s)", nullptr, result.timeouts);
        if (result.learnedMaxCount > 0) {
            parts << (isBitArea(result.area)
                          ? tr("at most %n bit(s) per request", nullptr, result.learnedMaxCount)
                          : tr("at most %n register(s) per request", nullptr, result.learnedMaxCount));
        }
        return parts.join(QStringLiteral(" · "));
    }

    /// Why an incomplete scan ended, and what helps.
    QString endText() const
    {
        const ScanResult &result = model->result();
        if (result.complete)
            return {};
        if (result.cancelled)
            return tr("Stopped before the end.");
        if (!result.error.ok()) {
            switch (result.error.error) {
            case ModbusError::ConnectionLost: return tr("The connection was lost before the end.");
            case ModbusError::NotConnected: return tr("Not connected: the scan ended before the end.");
            default: return tr("The scan ended early: %1").arg(result.error.message);
            }
        }
        if (result.timeouts >= lastBudget.maxTimeouts)
            return tr("Ended early: too many requests got no reply.");
        if (result.requests >= lastBudget.maxRequests)
            return tr("Request limit reached: raise it or use a shorter range.");
        return tr("The scan ended before the end.");
    }

    /// Long runs of registers that read 0; empty without one.
    QString zeroText() const
    {
        const ScanResult &result = model->result();
        if (isBitArea(result.area))
            return {};
        QStringList runs;
        bool more = false;
        const int size = int(result.cells.size());
        int first = 0;
        for (int i = 0; i <= size; ++i) {
            if (i < size && isReadable(result.cells.at(i)) && result.cells.at(i).value == 0)
                continue;
            if (i - first >= kZeroRun) {
                if (runs.size() < kShownRuns) {
                    runs << model->addressText(first) + QLatin1Char('-')
                                + QString::number(model->number(i - 1));
                } else {
                    more = true;
                }
            }
            first = i + 1;
        }
        if (runs.isEmpty())
            return {};
        QString list = runs.join(QStringLiteral(", "));
        if (more)
            list += QStringLiteral(", ...");
        return tr("%1 read 0: possibly not used (some devices answer 0 for missing registers).").arg(list);
    }

    void updateSummary()
    {
        if (!hasResult)
            return;
        const ScanResult &result = model->result();
        QStringList lines;
        if (!result.cells.isEmpty())
            lines << countsText();
        const QString end = endText();
        if (!end.isEmpty())
            lines << end;
        const bool silent = std::any_of(result.cells.cbegin(), result.cells.cend(), [](const ScanCell &c) {
            return c.state == ScanCell::State::NoReply;
        });
        if (silent) {
            lines << tr("The device does not answer for some addresses: try a shorter range. "
                        "Those marked \"no reply\" may still exist.");
        }
        const QString zeros = zeroText();
        if (!zeros.isEmpty())
            lines << zeros;
        summary->setText(lines.join(QLatin1Char('\n')));
    }

    /// The selected rows in table order, at most `limit` of them.
    QList<int> selectedRows(int limit) const
    {
        QList<int> rows;
        QItemSelection selection = table->selectionModel()->selection();
        std::sort(selection.begin(), selection.end(),
                  [](const QItemSelectionRange &a, const QItemSelectionRange &b) { return a.top() < b.top(); });
        for (const QItemSelectionRange &block : std::as_const(selection)) {
            // Blocks can overlap: go on after the last row taken.
            int row = rows.isEmpty() ? block.top() : std::max(block.top(), rows.last() + 1);
            for (; row <= block.bottom() && rows.size() < limit; ++row)
                rows.append(row);
        }
        return rows;
    }

    /// The tag the selection stands for; empty when it can't become one.
    std::optional<Tag> selectedTag() const
    {
        const QList<int> rows = selectedRows(3);
        const ScanResult &result = model->result();
        if (rows.isEmpty() || rows.size() > 2)
            return std::nullopt;
        Tag tag;
        tag.area = result.area;
        tag.address = quint16(result.start + rows.first());
        if (rows.size() == 1) {
            // A register that only reads as part of a pair can't be a 16-bit tag.
            if (result.cells.at(rows.first()).state != ScanCell::State::Value)
                return std::nullopt;
            tag.type = isBitArea(result.area) ? ValueType::Bool : ValueType::Int16;
            return tag;
        }
        if (isBitArea(result.area) || rows.at(1) != rows.at(0) + 1
            || !isReadable(result.cells.at(rows.at(0))) || !isReadable(result.cells.at(rows.at(1))))
            return std::nullopt;
        tag.type = ValueType(wideType->currentData().toInt());
        tag.byteOrder = ByteOrder(wideOrder->currentData().toInt());
        return tag;
    }

    void updateSelectionButtons()
    {
        createTag->setEnabled(createAllowed && selectedTag().has_value());
        createTag->setToolTip(!createAllowed
                                  ? createReason
                                  : tr("Select one readable address, or two consecutive registers for "
                                       "a 32-bit value."));
        copy->setEnabled(table->selectionModel()->hasSelection());
    }

    void copySelection() const
    {
        const QList<int> rows = selectedRows(model->rowCount());
        if (rows.isEmpty())
            return;
        const int columns = model->columnCount();
        QStringList cells;
        for (int c = 0; c < columns; ++c)
            cells << model->headerData(c, Qt::Horizontal, Qt::DisplayRole).toString();
        QString text = cells.join(QLatin1Char('\t')) + QStringLiteral("\r\n");
        for (const int row : rows) {
            for (int c = 0; c < columns; ++c)
                cells[c] = model->text(row, c);
            text += cells.join(QLatin1Char('\t')) + QStringLiteral("\r\n");
        }
        QGuiApplication::clipboard()->setText(text);
    }
};

RegisterExplorer::RegisterExplorer(QWidget *parent) : QDialog(parent), d(std::make_unique<Private>())
{
    setWindowTitle(tr("Explore registers"));
    d->q = this;
    d->model = new ScanModel(this);

    const auto label = [this](const QString &text, QWidget *buddy) {
        auto *l = new QLabel(text, this);
        l->setBuddy(buddy);
        return l;
    };

    d->area = new QComboBox(this);
    d->area->setObjectName(QStringLiteral("areaCombo"));
    for (const Area area : {Area::HoldingRegister, Area::InputRegister, Area::Coil, Area::DiscreteInput})
        d->area->addItem(areaLabel(area), int(area));
    d->start = new QLineEdit(this);
    d->start->setObjectName(QStringLiteral("startEdit"));
    d->start->setText(QStringLiteral("0"));
    d->start->setMaximumWidth(90);
    d->count = new QSpinBox(this);
    d->count->setObjectName(QStringLiteral("countSpin"));
    d->count->setRange(1, RegisterScan::kMaxRegisters);
    d->count->setValue(kStartCount);
    d->budget = new QSpinBox(this);
    d->budget->setObjectName(QStringLiteral("budgetSpin"));
    d->budget->setRange(1, kMaxBudget);
    d->budget->setValue(kStartBudget);
    d->budget->setToolTip(tr("The scan stops after this many requests, so that a slow device is not "
                             "flooded."));
    d->read = new QPushButton(tr("Read"), this);
    d->read->setObjectName(QStringLiteral("readButton"));
    d->read->setDefault(true);
    d->stop = new QPushButton(tr("Stop"), this);
    d->stop->setObjectName(QStringLiteral("stopButton"));
    d->stop->setAutoDefault(false);
    d->progress = new QProgressBar(this);
    d->progress->setObjectName(QStringLiteral("progressBar"));
    d->range = new QLabel(this);
    d->range->setObjectName(QStringLiteral("rangeLabel"));
    d->range->setWordWrap(true);

    d->wideType = new QComboBox(this);
    d->wideType->setObjectName(QStringLiteral("wideTypeCombo"));
    for (const ValueType type : {ValueType::Float32, ValueType::Int32, ValueType::UInt32})
        d->wideType->addItem(toString(type), int(type));
    d->wideOrder = new QComboBox(this);
    d->wideOrder->setObjectName(QStringLiteral("wideOrderCombo"));
    for (const ByteOrder order : {ByteOrder::ABCD, ByteOrder::CDAB, ByteOrder::BADC, ByteOrder::DCBA})
        d->wideOrder->addItem(toString(order), int(order));
    d->wideLabel = label(tr("32-bit values as"), d->wideType);

    d->table = new QTableView(this);
    d->table->setObjectName(QStringLiteral("resultTable"));
    d->table->setModel(d->model);
    d->table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    d->table->setSelectionBehavior(QAbstractItemView::SelectRows);
    d->table->setSelectionMode(QAbstractItemView::ExtendedSelection);
    d->table->setWordWrap(false);
    d->table->verticalHeader()->hide();
    // Fixed row heights: thousands of rows are never measured one by one.
    d->table->verticalHeader()->setSectionResizeMode(QHeaderView::Fixed);
    d->table->verticalHeader()->setDefaultSectionSize(d->table->fontMetrics().height() + 8);
    d->table->horizontalHeader()->setStretchLastSection(true);
    d->table->horizontalHeader()->setHighlightSections(false);

    d->summary = new QLabel(this);
    d->summary->setObjectName(QStringLiteral("summaryLabel"));
    d->summary->setTextFormat(Qt::PlainText);
    d->summary->setWordWrap(true);
    d->summary->setTextInteractionFlags(Qt::TextSelectableByMouse);

    d->createTag = new QPushButton(tr("Create tag from selection..."), this);
    d->createTag->setObjectName(QStringLiteral("createTagButton"));
    d->createTag->setAutoDefault(false);
    d->copy = new QPushButton(tr("Copy selection"), this);
    d->copy->setObjectName(QStringLiteral("copyButton"));
    d->copy->setAutoDefault(false);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    buttons->button(QDialogButtonBox::Close)->setAutoDefault(false);

    auto *inputs = new QHBoxLayout;
    inputs->addWidget(label(tr("Area"), d->area));
    inputs->addWidget(d->area);
    inputs->addWidget(label(tr("Start"), d->start));
    inputs->addWidget(d->start);
    inputs->addWidget(label(tr("Count"), d->count));
    inputs->addWidget(d->count);
    inputs->addStretch();
    auto *run = new QHBoxLayout;
    run->addWidget(label(tr("At most"), d->budget));
    run->addWidget(d->budget);
    run->addWidget(new QLabel(tr("requests"), this));
    run->addWidget(d->read);
    run->addWidget(d->stop);
    run->addWidget(d->progress, 1);
    run->addStretch();
    auto *wide = new QHBoxLayout;
    wide->addWidget(d->wideLabel);
    wide->addWidget(d->wideType);
    wide->addWidget(d->wideOrder);
    wide->addStretch();
    auto *bottom = new QHBoxLayout;
    bottom->addWidget(d->createTag);
    bottom->addWidget(d->copy);
    bottom->addStretch();
    bottom->addWidget(buttons);
    auto *layout = new QVBoxLayout(this);
    layout->addLayout(inputs);
    layout->addLayout(run);
    layout->addWidget(d->range);
    layout->addLayout(wide);
    layout->addWidget(d->table, 1);
    layout->addWidget(d->summary);
    layout->addLayout(bottom);
    resize(760, 600);

    connect(d->area, &QComboBox::currentIndexChanged, this, [this] { d->onAreaChanged(); });
    connect(d->start, &QLineEdit::textChanged, this, [this] { d->updateInputs(); });
    connect(d->count, &QSpinBox::valueChanged, this, [this] { d->updateInputs(); });
    connect(d->read, &QPushButton::clicked, this, [this] { d->startScan(); });
    connect(d->stop, &QPushButton::clicked, this, [this] {
        if (d->running)
            emit cancelRequested();
    });
    const auto wideChanged = [this] {
        d->model->setWide(ValueType(d->wideType->currentData().toInt()),
                          ByteOrder(d->wideOrder->currentData().toInt()));
    };
    connect(d->wideType, &QComboBox::currentIndexChanged, this, wideChanged);
    connect(d->wideOrder, &QComboBox::currentIndexChanged, this, wideChanged);
    connect(d->table->selectionModel(), &QItemSelectionModel::selectionChanged, this,
            [this] { d->updateSelectionButtons(); });
    // A reset empties the selection without a selectionChanged.
    connect(d->model, &QAbstractItemModel::modelReset, this, [this] { d->updateSelectionButtons(); });
    connect(d->createTag, &QPushButton::clicked, this, [this] {
        if (const std::optional<Tag> tag = d->selectedTag(); tag && d->createAllowed)
            emit createTagRequested(*tag);
    });
    connect(d->copy, &QPushButton::clicked, this, [this] { d->copySelection(); });
    auto *shortcut = new QShortcut(QKeySequence::Copy, d->table);
    shortcut->setContext(Qt::WidgetWithChildrenShortcut);
    connect(shortcut, &QShortcut::activated, this, [this] { d->copySelection(); });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    // Closing the window (button, title bar, Escape) gives up a running scan.
    connect(this, &QDialog::finished, this, [this] {
        if (d->running)
            emit cancelRequested();
    });

    d->setColumnWidths();
    d->updateInputs();
    d->updateSelectionButtons();
}

RegisterExplorer::~RegisterExplorer() = default;

void RegisterExplorer::setConnected(bool connected)
{
    d->connected = connected;
    d->updateInputs();
}

void RegisterExplorer::setAddressBase(int base)
{
    if (base == d->base)
        return;
    const std::optional<qint64> address = d->startAddress();
    d->base = base;
    d->model->setAddressBase(base);
    if (address)
        d->start->setText(QString::number(*address + base));
    d->updateSummary();
    d->updateInputs();
}

void RegisterExplorer::setCreateTagAllowed(bool allowed, const QString &reason)
{
    d->createAllowed = allowed;
    d->createReason = reason;
    d->updateSelectionButtons();
}

void RegisterExplorer::onScanProgress(int decided, int total)
{
    if (!d->running)
        return;
    d->progress->setRange(0, total);
    d->progress->setValue(decided);
}

void RegisterExplorer::onScanFinished(const ScanResult &result)
{
    if (d->running)
        d->finishScan(result);
}

} // namespace mb
