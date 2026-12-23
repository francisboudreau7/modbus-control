# Modbus Control — Quick Start

Read online: [https://francisboudreau7.github.io/modbus-control/](https://francisboudreau7.github.io/modbus-control/)

Your first lab, in about 10 minutes: do a step test on a simulated tank, measure the process and hand
in a report. You need no hardware. The Loop Simulator, installed with Modbus Control, plays the part of the
tank and its controller.

1. [Load the simulation](#1-load-the-simulation)
2. [Read the trend](#2-read-the-trend)
3. [Do the step test](#3-do-the-step-test)
4. [Read K, L and T](#4-read-k-l-and-t)
5. [Look at the tuning](#5-look-at-the-tuning)
6. [Save your work and make the report](#6-save-your-work-and-make-the-report)

The full [User Guide](USER_GUIDE.md) explains every option.
Version française : [Guide de démarrage rapide](fr/GUIDE_DEMARRAGE_RAPIDE.md).

Do you have a real controller? Do this lab first, then see
[Using an ABB CM50 controller](CM50.md), or [Tags](USER_GUIDE.md#tags) for any other Modbus TCP device.

**Before you start:** install Modbus Control with the installer, or run the
[portable version](USER_GUIDE.md#portable-version). The interface is in English or French: choose it in
**Options > Language**.

## 1. Load the simulation

1. Start **Modbus Control**.
2. Choose **Simulation > Load simulation...**
3. Select **Level loop LIC-101, step test** and click **Load**.

The Loop Simulator opens in its own window, and Modbus Control connects to it by itself. The simulator
shows a tank: a pump and a control valve fill it, and a hand valve lets it drain. Leave that window open.

The **Tags** table shows four values read from the simulator:

| Tag | What it is |
|---|---|
| **LT-101 PV** | the measured level, in % (the process value) |
| **LIC-101 SP** | the setpoint of the level controller |
| **LIC-101 OUT** | the controller output: the opening of the control valve, in % |
| **LIC-101 A/M** | automatic or manual. It is in manual here, so the output stays where you put it. |

## 2. Read the trend

The trend draws the level and the output as they are read, ten times per second. Both are flat, at about
50 %: the tank receives as much water as it loses.

- The mouse wheel zooms in time. Dragging with the right button moves the view.
- The list above the trend sets how much time you see. Choose **5 min**: the test lasts about
  3 minutes.

## 3. Do the step test

A step test changes the controller output once and watches how the process answers.

1. Open the **Analysis** tab, on the right. In **1. Signals**, the process value (**LT-101 PV**) and the
   controller output (**LIC-101 OUT**) are already chosen.
2. In **2. Cursors**, click **Step test...** The strip that opens says whether the level is steady. Wait
   until it is: a test that starts on a moving level gives wrong results.
3. In **New output**, type `60`. The strip shows the change, +10 %.
4. Click **Write the step...** and confirm the write. Cursor **C1** is placed for you, just before the
   step.
5. Watch the level rise. It starts a few seconds after the output, climbs quickly, then more and more
   slowly. Don't change anything in the meantime.
6. After about 3 minutes the strip says that the level looks settled. Check the curve yourself: is it
   really flat? Then click **Place C2 here**.

![The guided step test, when the PV looks settled](images/en/step-settled.png)

You can also do all this by hand, with **Quick write** and **Place cursors**. See
[Analysis](USER_GUIDE.md#analysis-step-response) in the User Guide.

## 4. Read K, L and T

The **3. Model** group now shows a simple model of the tank. Its curve is drawn over the
measured level.

![K, L and T in the Analysis panel](images/en/results.png)

| Value | What it means | You should find about |
|---|---|---|
| **K**, process gain | how much the level changes for 1 % of output | 2.2 %/% |
| **L**, dead time | how long the level waits before it moves | 4 s |
| **T**, time constant | how fast it then rises: 63.2 % of the change takes L + T | 32 s |

Check K yourself. The level went from 50 % to about 72 %, and the output from 50 % to 60 %:
K = (72 − 50) / (60 − 50) = 2.2.

Hover over any value to see how it was calculated. If yours are far from the table, look at the cursors
first: C1 must be just before the step, and C2 on the flat part after it.

## 5. Look at the tuning

**4. Tuning** turns K, L and T into settings for a P, PI or PID controller. Choose another **Rule** and
compare: some rules are fast and overshoot, others are slower and calmer. The choice is yours, and
depends on what the process can accept.

The next lab tries these settings in automatic:
[Closed loop](LOOP_SIMULATOR.md#exercise-closed-loop).

## 6. Save your work and make the report

1. **Export > Lab report (PDF)...** Type your names, your group and your comments, then click
   **Export PDF...** The report contains the trend, the cursors, the results and the tuning.
2. **File > Save session...** keeps the recording, the cursors and the tags in one file. Open it later with
   **File > Open session...**, even without the simulator.

If you forget, Modbus Control asks before it closes with an unsaved recording.

## What to do next

- **Repeat the test at another level.** Step the output from 50 to 30 %. K and T are both smaller: a tank
  is not linear, so a tuning is good only near the level where you measured it.
- **Try a faster or a slower process.** Load the
  [flow loop](LOOP_SIMULATOR.md#exercise-flow-loop) (it settles in seconds) or the
  [temperature loop](LOOP_SIMULATOR.md#exercise-temperature-loop) (it takes minutes).
- **Connect a real device.** See [Using an ABB CM50 controller](CM50.md). Never write to a controller
  that runs a real process unless you are allowed to.
