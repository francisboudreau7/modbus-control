#pragma once

#include "SignalGen.h"

#include <QList>
#include <QString>

#include <optional>

namespace mbsim {

/// Drives input register `inputAddress` with a simulated signal.
struct SignalBinding {
    quint16 inputAddress = 0; ///< first register; 2-register formats also use inputAddress + 1
    SignalParams params;
    RegisterFormat format = RegisterFormat::Int16;
    WordOrder byteOrder = WordOrder::ABCD; ///< 2-register formats only
};

/// Initial value written into holding registers `address` (and address + 1 for 2-register
/// formats) when the server starts. The registers stay writable like every holding register.
struct HoldingValue {
    quint16 address = 0; ///< first register; 2-register formats also use address + 1
    double value = 0.0;
    RegisterFormat format = RegisterFormat::Int16;
    WordOrder byteOrder = WordOrder::ABCD; ///< 2-register formats only
};

/// v1.3.4: drives discrete input `discreteAddress`.
struct BitBinding {
    enum class Kind : quint8 {
        Square, ///< ON during the first half of each periodS, OFF during the second (from t = 0)
        Echo,   ///< follows coil `coil` (the value a client last wrote there)
    };
    quint16 discreteAddress = 0;
    Kind kind = Kind::Square;
    double periodS = 4.0; ///< Square only, > 0
    quint16 coil = 0;     ///< Echo only, < coilCount
};

/// The four register areas of the server.
enum class RegisterArea : quint8 { Holding, Input, Coil, Discrete };

/// Addresses from..to (both included) that do not exist in `area`.
struct AddressHole {
    RegisterArea area = RegisterArea::Holding;
    quint16 from = 0;
    quint16 to = 0;

    friend bool operator==(const AddressHole &, const AddressHole &) = default;
};

/// What a request that touches a hole, or goes past the end of its area, gets.
enum class BadAddress : quint8 {
    Exception, ///< exception 2 (illegal data address)
    Silent,    ///< no reply; the connection stays open
    Zeros,     ///< missing addresses read as 0 / OFF, and writes to them are accepted and lost
};

/// Test server configuration. Registers are mapped from address 0.
///
/// server.json (every key optional; missing keys keep the defaults below):
/// {
///   "host": "127.0.0.1", "port": 1502, "unitId": 1,
///   "holdingCount": 200, "inputCount": 64, "tickMs": 50,
///   "delayMs": 0, "dropPercent": 0, "verbose": false, "logWrites": false, "strict32Bit": false,
///   "signals": [ { "input": 0, "kind": "sine"|"triangle"|"sawtooth"|"square"|"counter"|
///                  "noise"|"lag"|"constant", "amplitude": 1000, "offset": 0,
///                  "periodS": 5, "tauS": 2, "deadTimeS": 0, "source": 100,
///                  "format": "int16"|"int32"|"float32", "byteOrder": "ABCD"|"CDAB"|"BADC"|"DCBA" },
///                ... ],
///   "holding": [ { "address": 110, "value": 52.3,
///                  "format": "int16"|"uint16"|"int32"|"uint32"|"float32", "byteOrder": "ABCD"|... },
///                ... ],
///   "coilCount": 16, "discreteCount": 16,                                     (v1.3.4)
///   "coils": [ { "address": 3, "value": true }, ... ],                        (v1.3.4)
///   "bitSignals": [ { "discrete": 0, "kind": "square", "periodS": 4 },        (v1.3.4)
///                   { "discrete": 1, "kind": "echo", "coil": 0 }, ... ],
///   "holes": [ { "area": "holding"|"input"|"coil"|"discrete", "from": 40, "to": 99 }, ... ],
///   "badAddress": "exception"|"silent"|"zeros",
///   "maxReadRegisters": 125, "maxReadBits": 2000,
///   "pairs": [ { "area": "holding"|"input", "address": 10 }, ... ]
/// }
/// The last five keys imitate real devices, for exploring an unknown register map; complete
/// examples are in server/profiles. A read longer than maxReadRegisters / maxReadBits is refused
/// with exception 3 (illegal data value). "pairs" adds 32-bit pairs for strict32Bit. A signal or
/// value placed in a hole is an error, and so is an echo of a coil in a hole.
/// v1.3.4 bits: coils 0..coilCount-1 are read (FC01) / written (FC05, FC15) by clients and start
/// OFF unless listed in "coils"; discrete inputs 0..discreteCount-1 (FC02) are OFF unless driven
/// by a "bitSignals" entry. "coils" / "bitSignals", when present, replace the defaults. Each
/// discrete input is driven by at most one entry. RequestLog prints FC01/02/05/15 requests
/// (verbose) and coil writes (logWrites) as "write coil(s) addr=... value(s)=ON/OFF".
/// "host" defaults to loopback because the server has no authentication; use "0.0.0.0" to
/// accept remote clients.
/// If "signals" is present it replaces the default bindings entirely. If "holding" is present
/// it replaces the default initial values; without it, default values that do not fit below
/// holdingCount are dropped (so files written before "holding" existed still load). Defaults the
/// file does not mention are also dropped where they meet its "holes" or cut across its "pairs".
struct ServerConfig {
    QString host = QStringLiteral("127.0.0.1");
    quint16 port = 1502;
    int unitId = 1;
    int holdingCount = 200; ///< HR 0..holdingCount-1, all read/write, initially 0
    int inputCount = 64;    ///< IR 0..inputCount-1, unbound ones stay 0
    int tickMs = 50;        ///< simulation update period
    int delayMs = 0;        ///< fault injection: delay before every reply
    double dropPercent = 0; ///< fault injection: chance (0..100) to drop a client per request
    bool verbose = false;   ///< log each request to stdout
    bool logWrites = false; ///< log only write requests (hex registers, 32-bit decodings)
    /// Behave like devices (e.g. the ABB CM50) that refuse to split a 32-bit value: a read (FC03,
    /// FC04) or write (FC06, FC16) whose register range covers only one of the two registers of a
    /// 32-bit "holding" entry (holding registers) or 32-bit signal binding (input registers) is
    /// answered with exception 2 (illegal data address) and changes nothing. Command line
    /// --strict-32bit. Default off.
    bool strict32Bit = false;
    QList<SignalBinding> signalBindings;
    QList<HoldingValue> holdingValues; ///< written into the holding registers at start
    int coilCount = 16;     ///< v1.3.4: coils 0..coilCount-1 (1..65536)
    int discreteCount = 16; ///< v1.3.4: discrete inputs 0..discreteCount-1 (1..65536)
    QList<quint16> coilsOn; ///< v1.3.4: coils that start ON ("coils" entries with value true)
    QList<BitBinding> bitBindings; ///< v1.3.4
    QList<AddressHole> holes;
    BadAddress badAddress = BadAddress::Exception; ///< command line --bad-address <mode>
    int maxReadRegisters = 125; ///< 1..125, FC03, FC04 (and the read part of FC23)
    int maxReadBits = 2000;     ///< 1..2000, FC01, FC02
    /// First register of extra 32-bit pairs for strict32Bit (holding and input registers), besides
    /// those of holdingValues and signalBindings.
    QList<quint16> holdingPairs;
    QList<quint16> inputPairs;

    /// Defaults: IR0 sine(1000, 5 s), IR1 triangle(1000, 10 s), IR2 counter,
    /// IR3 square(1000, 4 s), IR4 noise(100), IR5 sawtooth(1000, 8 s),
    /// IR10 lag following HR100 (tau 2 s, dead time 1 s),
    /// IR20-21 float32 ABCD sine(123.456, 5 s), IR22-23 float32 CDAB sine(123.456, 5 s),
    /// IR24-25 int32 ABCD sawtooth(100000, 8 s).
    /// Holding: HR110-111 float32 CDAB 52.3 (CM50-like setpoint), HR120-121 int32 ABCD 100.
    /// Bits (v1.3.4): 16 coils, all OFF; 16 discrete inputs: DI0 square 4 s, DI1 echo of coil 0,
    /// DI2 echo of coil 1.
    static ServerConfig defaults();
};

/// Parses server.json content on top of ServerConfig::defaults(). Fails on invalid
/// JSON, wrong value types, unknown signal kind, out-of-range values (port 0, counts
/// outside 1..65536, binding address + registerCount(format) > inputCount, Lag source >=
/// holdingCount, unknown format/byteOrder strings,
/// periodS/tauS <= 0, deadTimeS outside 0..60, tickMs < 1, dropPercent outside 0..100,
/// holding entries that do not fit below holdingCount, overlap each other, have an
/// unknown key, a missing address/value, a non-finite value, or a value outside the
/// format's range (integer formats also need a whole number); v1.3.4: coil entries outside
/// coilCount or with a non-boolean value, bitSignals with an unknown kind or key, a discrete
/// address outside discreteCount, two entries for one discrete input, periodS <= 0, or an echo
/// coil outside coilCount); holes with an unknown area or key, from > to, outside their area or
/// overlapping; a hole under a holding or coil entry, a signal, an echoed coil or a pair; an unknown
/// badAddress; maxReadRegisters / maxReadBits out of range; pairs that do not fit in their area or
/// overlap another 32-bit pair without being the same.
std::optional<ServerConfig> parseServerConfig(const QByteArray &json, QString *error = nullptr);
std::optional<ServerConfig> loadServerConfig(const QString &path, QString *error = nullptr);

} // namespace mbsim
