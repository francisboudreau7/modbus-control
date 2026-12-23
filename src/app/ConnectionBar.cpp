#include "ConnectionBar.h"

#include <QAbstractItemView>
#include <QComboBox>
#include <QEvent>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QRegularExpressionValidator>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QValidator>

#include <algorithm>

// The recent servers are the items of the Host list; each item keeps its RecentHost.
Q_DECLARE_METATYPE(mb::RecentHost)

namespace mb {

namespace {

// Matches an IPv4 dotted quad (each octet 0..255) or exactly "localhost".
const QString kHostPattern = QStringLiteral(
    R"(^(?:(?:25[0-5]|2[0-4]\d|1\d\d|[1-9]?\d)\.){3}(?:25[0-5]|2[0-4]\d|1\d\d|[1-9]?\d)$|^localhost$)");

QString stateColor(ConnectionState state)
{
    switch (state) {
    case ConnectionState::Disconnected: return QStringLiteral("#9e9e9e");
    case ConnectionState::Connecting:   return QStringLiteral("#f2c200");
    case ConnectionState::Connected:    return QStringLiteral("#2e9e44");
    case ConnectionState::Reconnecting: return QStringLiteral("#f08c00");
    }
    return QStringLiteral("#9e9e9e");
}

} // namespace

QString ConnectionBar::stateText(ConnectionState state)
{
    switch (state) {
    case ConnectionState::Disconnected: return tr("Disconnected");
    case ConnectionState::Connecting: return tr("Connecting");
    case ConnectionState::Connected: return tr("Connected");
    case ConnectionState::Reconnecting: return tr("Reconnecting");
    }
    return {};
}

ConnectionBar::ConnectionBar(QWidget *parent) : QWidget(parent)
{
    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(4, 2, 4, 2);
    layout->setSpacing(6);

    m_led = new QLabel(this);
    m_led->setFixedSize(12, 12);
    layout->addWidget(m_led);

    layout->addWidget(new QLabel(tr("Host"), this));
    m_host = new QComboBox(this);
    m_host->setObjectName(QStringLiteral("hostCombo"));
    m_host->setEditable(true);
    // Typed text is never added to the list, and no completion pops up over the field.
    m_host->setInsertPolicy(QComboBox::NoInsert);
    m_host->setCompleter(nullptr);
    m_host->setFixedWidth(140); // the longest address and the arrow
    QLineEdit *hostEdit = m_host->lineEdit();
    hostEdit->setPlaceholderText(QStringLiteral("127.0.0.1"));
    hostEdit->setToolTip(tr("IPv4 address or localhost"));
    m_host->setToolTip(tr("IPv4 address or localhost"));
    hostEdit->setValidator(
        new QRegularExpressionValidator(QRegularExpression(kHostPattern), hostEdit));
    hostEdit->installEventFilter(this);
    m_host->installEventFilter(this);
    layout->addWidget(m_host);

    auto makeSpin = [this, layout](const QString &label, int min, int max, const QString &suffix,
                                   int width) {
        layout->addWidget(new QLabel(label, this));
        auto *spin = new QSpinBox(this);
        spin->setRange(min, max);
        if (!suffix.isEmpty())
            spin->setSuffix(suffix);
        // The style's arrow buttons need room too: never go below the size hint.
        spin->setFixedWidth(std::max(width, spin->sizeHint().width()));
        layout->addWidget(spin);
        return spin;
    };

    m_port = makeSpin(tr("Port"), 1, 65535, QString(), 70);
    m_unit = makeSpin(tr("Unit"), 0, 247, QString(), 60);
    m_timeout = makeSpin(tr("Timeout"), 100, 60000, QStringLiteral(" ms"), 90);
    m_period = makeSpin(tr("Period"), 100, 60000, QStringLiteral(" ms"), 90);

    m_button = new QPushButton(this);
    m_button->setFixedWidth(100);
    layout->addWidget(m_button);
    layout->addStretch(1);

    connect(hostEdit, &QLineEdit::textChanged, this, [this] { updateButton(); });
    connect(hostEdit, &QLineEdit::textEdited, this, [this](const QString &text) {
        m_typedHost = text;
        emit settingsEdited();
    });
    connect(m_host, &QComboBox::activated, this, [this](int index) { onRecentChosen(index); });
    connect(m_port, &QSpinBox::valueChanged, this, [this] { emit settingsEdited(); });
    connect(m_unit, &QSpinBox::valueChanged, this, [this] { emit settingsEdited(); });
    connect(m_timeout, &QSpinBox::valueChanged, this, [this] { emit settingsEdited(); });
    connect(m_period, &QSpinBox::valueChanged, this, [this] { emit settingsEdited(); });

    connect(m_button, &QPushButton::clicked, this, [this] {
        if (m_state == ConnectionState::Disconnected)
            emit connectRequested(settings());
        else
            emit disconnectRequested();
    });

    setSettings(ConnectionSettings{});
    setState(ConnectionState::Disconnected, QString());
}

ConnectionSettings ConnectionBar::settings() const
{
    ConnectionSettings s;
    s.host = m_host->lineEdit()->text();
    s.port = static_cast<quint16>(m_port->value());
    s.unitId = m_unit->value();
    s.timeoutMs = m_timeout->value();
    s.pollPeriodMs = m_period->value();
    return s;
}

void ConnectionBar::setSettings(const ConnectionSettings &settings)
{
    {
        QSignalBlocker b2(m_port);
        QSignalBlocker b3(m_unit);
        QSignalBlocker b4(m_timeout);
        QSignalBlocker b5(m_period);
        m_port->setValue(settings.port);
        m_unit->setValue(settings.unitId);
        m_timeout->setValue(settings.timeoutMs);
        m_period->setValue(settings.pollPeriodMs);
    }
    setHostText(settings.host);
    updateButton();
}

void ConnectionBar::setHostText(const QString &text)
{
    m_typedHost = text;
    QLineEdit *edit = m_host->lineEdit();
    QSignalBlocker blocker(edit);
    edit->setText(text);
}

void ConnectionBar::setRecentHosts(const QList<RecentHost> &hosts)
{
    // Rebuilding the items must not change the text in the field: keep it and put it back.
    QLineEdit *edit = m_host->lineEdit();
    const QString text = edit->text();
    {
        QSignalBlocker blocker(m_host);
        m_host->clear();
        for (const RecentHost &host : hosts) {
            const QString label = tr("%1:%2 unit %3").arg(host.host).arg(host.port).arg(host.unitId);
            m_host->addItem(label, QVariant::fromValue(host));
        }
        if (!hosts.isEmpty()) {
            m_host->insertSeparator(m_host->count());
            m_host->addItem(tr("Clear list")); // no data: this row clears the list
        }
        m_host->setCurrentIndex(-1);
    }
    // The field is only as wide as an address; the list also shows the port and the unit.
    int width = 0;
    for (int i = 0; i < m_host->count(); ++i)
        width = std::max(width, m_host->fontMetrics().horizontalAdvance(m_host->itemText(i)));
    m_host->view()->setMinimumWidth(hosts.isEmpty() ? 0 : width + 32);
    if (edit->text() != text) {
        QSignalBlocker blocker(edit);
        edit->setText(text);
    }
    updateButton();
}

void ConnectionBar::onRecentChosen(int index)
{
    const QVariant item = m_host->itemData(index);
    // The combo box has already written the item's text into the field: take it back first.
    m_host->setCurrentIndex(-1);

    if (!item.isValid()) {
        setHostText(m_typedHost);
        emit recentHostsCleared();
        return;
    }

    const RecentHost chosen = item.value<RecentHost>();
    const bool changed = chosen.host != m_typedHost || m_port->value() != chosen.port
                         || m_unit->value() != chosen.unitId;
    {
        QSignalBlocker b1(m_port);
        QSignalBlocker b2(m_unit);
        m_port->setValue(chosen.port);
        m_unit->setValue(chosen.unitId);
    }
    setHostText(chosen.host);
    updateButton();
    if (changed)
        emit settingsEdited();
}

bool ConnectionBar::eventFilter(QObject *watched, QEvent *event)
{
    // The closed combo box would change the host on the wheel and on Up/Down: the host changes
    // only by typing or by choosing a server. With the list open, the list gets the keys itself.
    if (event->type() == QEvent::Wheel)
        return true;
    if (event->type() == QEvent::KeyPress && (watched == m_host || watched == m_host->lineEdit())) {
        const int key = static_cast<QKeyEvent *>(event)->key();
        if ((key == Qt::Key_Up || key == Qt::Key_Down) && !m_host->view()->isVisible())
            return true;
        // Enter is taken here, not by returnPressed: the line edit ignores it, so the combo box
        // would pass it on and the connection would be requested twice.
        if (key == Qt::Key_Return || key == Qt::Key_Enter) {
            if (m_state == ConnectionState::Disconnected && hasValidInput())
                emit connectRequested(settings());
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

bool ConnectionBar::hasValidInput() const
{
    QString text = m_host->lineEdit()->text();
    int pos = 0;
    const QValidator *validator = m_host->lineEdit()->validator();
    return validator && validator->validate(text, pos) == QValidator::Acceptable;
}

void ConnectionBar::setState(ConnectionState state, const QString &detail)
{
    m_state = state;

    const bool editable = state == ConnectionState::Disconnected;
    m_host->setEnabled(editable);
    m_port->setEnabled(editable);
    m_unit->setEnabled(editable);
    m_timeout->setEnabled(editable);
    m_period->setEnabled(editable);

    m_led->setStyleSheet(QStringLiteral("border-radius:6px; background:%1;").arg(stateColor(state)));
    m_led->setToolTip(detail.isEmpty() ? stateText(state) : detail);

    updateButton();
}

void ConnectionBar::updateButton()
{
    if (m_state == ConnectionState::Disconnected) {
        m_button->setText(tr("Connect"));
        m_button->setEnabled(hasValidInput());
    } else {
        m_button->setText(tr("Disconnect"));
        m_button->setEnabled(true);
    }
}

} // namespace mb
