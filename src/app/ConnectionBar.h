#pragma once

#include "ModbusConnection.h"
#include "PollWorker.h"
#include "RecentList.h"

#include <QWidget>

class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;

namespace mb {

/// Toolbar widget with the connection fields and the Connect/Disconnect button.
/// Layout (one row): status LED, Host [line edit], Port [1..65535], Unit [0..247],
/// Timeout ms [100..60000], Period ms [100..60000], Connect button.
/// v1.4.3: Host is an editable combo box ("hostCombo") whose list holds the recent servers,
/// "192.168.1.50:502 unit 1", then a separator and "Clear list" (no entries: an empty list, no
/// "Clear list"). Choosing a server fills Host, Port and Unit and emits settingsEdited() once
/// (only when something changed); the edit line then shows the host alone. "Clear list" keeps the
/// fields and emits recentHostsCleared(). Typing never completes or changes the text by itself.
/// Pure view: it never talks to the PollWorker itself.
class ConnectionBar : public QWidget
{
    Q_OBJECT
public:
    explicit ConnectionBar(QWidget *parent = nullptr);

    /// Current field values.
    ConnectionSettings settings() const;
    /// Fills the fields; does not emit settingsEdited().
    void setSettings(const ConnectionSettings &settings);
    /// False when the host field is empty (Connect is disabled then).
    bool hasValidInput() const;
    /// v1.4.3: replaces the recent servers in the Host list; the fields do not change and nothing
    /// is emitted.
    void setRecentHosts(const QList<mb::RecentHost> &hosts);

public slots:
    /// Disconnected: fields editable, button "Connect", grey LED.
    /// Connecting: fields read-only, button "Disconnect", yellow LED.
    /// Connected: fields read-only, button "Disconnect", green LED.
    /// Reconnecting: fields read-only, button "Disconnect", orange LED.
    /// `detail` becomes the LED tooltip.
    void setState(mb::ConnectionState state, const QString &detail);

signals:
    /// Button pressed while Disconnected.
    void connectRequested(const mb::ConnectionSettings &settings);
    /// Button pressed in any other state.
    void disconnectRequested();
    /// The user changed any field (used for the project's modified flag).
    void settingsEdited();
    /// v1.4.3: the user chose "Clear list" (the owner clears the stored list and calls
    /// setRecentHosts({})).
    void recentHostsCleared();

private:
    // Implementation-defined; the task may change the private section freely.
    void updateButton();
    static QString stateText(ConnectionState state);
    /// Shows `text` in the Host line edit as the typed host (no textEdited signal).
    void setHostText(const QString &text);
    /// A row of the Host list was chosen: a server (fills the fields) or "Clear list".
    void onRecentChosen(int index);
    /// Ignores the mouse wheel and Up/Down over the closed Host list (they would change the text).
    bool eventFilter(QObject *watched, QEvent *event) override;

    ConnectionState m_state = ConnectionState::Disconnected;
    /// The host as the user typed it (or set it): what "Clear list" puts back in the field.
    QString m_typedHost;
    QLabel *m_led = nullptr;
    QComboBox *m_host = nullptr; ///< "hostCombo": the Host field and its recent list
    QSpinBox *m_port = nullptr;
    QSpinBox *m_unit = nullptr;
    QSpinBox *m_timeout = nullptr;
    QSpinBox *m_period = nullptr;
    QPushButton *m_button = nullptr;
};

} // namespace mb
