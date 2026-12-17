#pragma once

// Drives the level loop 101 (LoopModel) through fixed scenarios and writes every state value as
// CSV. Header-only and limited to the LoopModel API of v1.4.1, so the same code ran against the
// v1.4.1 sources to make tests/data/level101-golden-1.4.1.csv; tst_physicsrules runs it against
// the current sources and compares.

#include "LoopModel.h"

#include <QByteArray>

#include <cstdio>
#include <functional>

namespace mbtest {

inline QByteArray levelGoldenCsv()
{
    using namespace mbloop;
    QByteArray out = "scenario,t,levelM,outPct,spPct,stemPct,pvPct,pumpPressureBar,qFcv,qIn,qHv,"
                     "qOverflow,overflowing,autoMode,relayMode,relayBiasPct\n";
    const auto row = [&out](int scenario, const LoopModel &m) {
        const LoopState s = m.state();
        char line[512];
        std::snprintf(line, sizeof line,
                      "%d,%.17g,%.17g,%.17g,%.17g,%.17g,%.17g,%.17g,%.17g,%.17g,%.17g,%.17g,%d,%d,%d,%.17g\n",
                      scenario, s.timeS, s.levelM, s.outPct, s.spPct, s.stemPct, s.pvPct,
                      s.pumpPressureBar, s.qFcv, s.qIn, s.qHv, s.qOverflow, s.overflowing ? 1 : 0,
                      s.autoMode ? 1 : 0, s.relayMode ? 1 : 0, s.relayBiasPct);
        out += line;
    };
    // Runs `seconds` in uneven chunks (0.37 s) so the step carry is exercised, one row per ~2 s,
    // calling `at(t)` before each chunk for events.
    const auto run = [&row](int scenario, LoopModel &m, double seconds,
                            const std::function<void(double)> &at) {
        double t = 0.0;
        double nextRow = 0.0;
        while (t < seconds) {
            at(t);
            m.advance(0.37);
            t += 0.37;
            if (t >= nextRow) {
                row(scenario, m);
                nextRow += 2.0;
            }
        }
    };

    { // 1: defaults, Manual, OUT steps
        LoopModel m(1);
        m.reset(LoopParams{}, 50.0);
        run(1, m, 400.0, [&m](double t) {
            if (t >= 10.0 && t < 10.37) m.setOut(70.0);
            if (t >= 200.0 && t < 200.37) m.setOut(30.0);
        });
    }
    { // 2: Auto PID with D, SP steps, HV disturbance, more noise
        LoopModel m(7);
        LoopParams p;
        p.ltNoisePct = 0.5;
        m.reset(p, 50.0);
        PidSettings pid;
        pid.kp = 2.0;
        pid.tiS = 60.0;
        pid.tdS = 5.0;
        m.setPid(pid);
        m.setAuto(true);
        run(2, m, 500.0, [&m](double t) {
            if (t >= 20.0 && t < 20.37) m.setSp(65.0);
            if (t >= 250.0 && t < 250.37) {
                LoopParams q = m.params();
                q.hvOpeningPct = 70.0;
                m.setParams(q);
            }
            if (t >= 400.0 && t < 400.37) m.setSp(40.0);
        });
    }
    { // 3: pumped outlet (integrating), Auto, pump flow change, back to Manual
        LoopModel m(3);
        LoopParams p;
        p.outletMode = OutletMode::Pump;
        p.outletPumpLpm = 150.0;
        m.reset(p, LoopModel::balancingOutPct(p));
        PidSettings pid;
        pid.kp = 3.0;
        pid.tiS = 120.0;
        m.setPid(pid);
        m.setAuto(true);
        run(3, m, 500.0, [&m](double t) {
            if (t >= 30.0 && t < 30.37) m.setSp(60.0);
            if (t >= 200.0 && t < 200.37) {
                LoopParams q = m.params();
                q.outletPumpLpm = 180.0;
                m.setParams(q);
            }
            if (t >= 420.0 && t < 420.37) m.setAuto(false);
        });
    }
    { // 4: relay test on, then off
        LoopModel m(11);
        m.reset(LoopParams{}, 50.0);
        RelaySettings r;
        r.dPct = 15.0;
        r.hPct = 1.0;
        m.setRelay(r);
        run(4, m, 400.0, [&m](double t) {
            if (t >= 5.0 && t < 5.37) m.setRelayOn(true);
            if (t >= 300.0 && t < 300.37) m.setRelayOn(false);
        });
    }
    { // 5: overflow (OUT 100 %, HV nearly shut), then drain
        LoopModel m(5);
        LoopParams p;
        p.hvOpeningPct = 10.0;
        m.reset(p, 50.0);
        run(5, m, 600.0, [&m](double t) {
            if (t >= 1.0 && t < 1.37) m.setOut(100.0);
            if (t >= 450.0 && t < 450.37) {
                LoopParams q = m.params();
                q.hvOpeningPct = 100.0;
                m.setParams(q);
                m.setOut(0.0);
            }
        });
    }
    { // 6: edge settings: no dead time, instant valve, no damping, big noise, slow pump
        LoopModel m(9);
        LoopParams p;
        p.deadTimeS = 0.0;
        p.fcvStrokeS = 0.0;
        p.ltDampingS = 0.0;
        p.ltNoisePct = 2.0;
        p.pumpSpeedPct = 60.0;
        m.reset(p, 50.0);
        PidSettings pid;
        pid.kp = 0.8;
        pid.tiS = 20.0;
        pid.reverse = true;
        m.setPid(pid);
        run(6, m, 300.0, [&m](double t) {
            if (t >= 10.0 && t < 10.37) m.setAuto(true);
            if (t >= 100.0 && t < 100.37) m.setSp(30.0);
            if (t >= 150.0 && t < 150.37) {
                LoopParams q = m.params();
                q.deadTimeS = 10.0;
                q.fcvStrokeS = 30.0;
                m.setParams(q);
            }
        });
    }
    { // 7: scenario-style state set: level, stem and pipe set directly, then Manual run
        LoopModel m(13);
        m.reset(LoopParams{}, 40.0);
        m.setLevelM(0.8);
        m.setStemPct(20.0);
        m.fillPipe();
        run(7, m, 200.0, [](double) {});
    }
    return out;
}

} // namespace mbtest
