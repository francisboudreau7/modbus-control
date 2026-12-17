#include "SimulationCatalog.h"

#include <QCoreApplication>

namespace mb {

QList<SimulationEntry> builtInSimulations()
{
    return {
        {QStringLiteral("loop101-step"),
         QCoreApplication::translate("mb::SimulationCatalog", "Level loop LIC-101, step test"),
         QCoreApplication::translate("mb::SimulationCatalog",
                                     "Tank level loop with its regulator, starting at a steady level."),
         QStringLiteral("loop101-step.mbloop"), QStringLiteral("loop101.mbproj")},
        {QStringLiteral("loop101-pumped"),
         QCoreApplication::translate("mb::SimulationCatalog",
                                     "Level loop LIC-101, pumped outlet (integrating)"),
         QCoreApplication::translate("mb::SimulationCatalog",
                                     "Tank level loop whose outlet is a constant-flow pump, so the level "
                                     "integrates the imbalance."),
         QStringLiteral("loop101-integrating.mbloop"), QStringLiteral("loop101.mbproj")},
        {QStringLiteral("flow201-step"),
         QCoreApplication::translate("mb::SimulationCatalog", "Flow loop FIC-201, step test"),
         QCoreApplication::translate("mb::SimulationCatalog",
                                     "Pumped flow line with a control valve, starting in Manual at a steady flow."),
         QStringLiteral("flow201-step.mbloop"), QStringLiteral("flow201.mbproj")},
        {QStringLiteral("flow201-sticky-valve"),
         QCoreApplication::translate("mb::SimulationCatalog", "Flow loop FIC-201, sticky valve"),
         QCoreApplication::translate("mb::SimulationCatalog",
                                     "Flow loop in Auto with a valve that sticks, so the flow cycles around the setpoint."),
         QStringLiteral("flow201-sticky-valve.mbloop"), QStringLiteral("flow201.mbproj")},
        {QStringLiteral("flow201-linear-valve"),
         QCoreApplication::translate("mb::SimulationCatalog", "Flow loop FIC-201, linear valve"),
         QCoreApplication::translate("mb::SimulationCatalog",
                                     "Flow loop with a linear valve, whose gain is high at small openings."),
         QStringLiteral("flow201-linear-valve.mbloop"), QStringLiteral("flow201.mbproj")},
        {QStringLiteral("temp301-step"),
         QCoreApplication::translate("mb::SimulationCatalog", "Temperature loop TIC-301, step test"),
         QCoreApplication::translate("mb::SimulationCatalog",
                                     "Steam-heated tank with a long lag, starting in Manual at a steady temperature."),
         QStringLiteral("temp301-step.mbloop"), QStringLiteral("temp301.mbproj")},
        {QStringLiteral("temp301-low-flow"),
         QCoreApplication::translate("mb::SimulationCatalog", "Temperature loop TIC-301, low through-flow"),
         QCoreApplication::translate("mb::SimulationCatalog",
                                     "Steam-heated tank at half the through-flow: more gain and a slower response."),
         QStringLiteral("temp301-low-flow.mbloop"), QStringLiteral("temp301.mbproj")},
        {QStringLiteral("temp301-cold-inlet"),
         QCoreApplication::translate("mb::SimulationCatalog", "Temperature loop TIC-301, cold inlet (disturbance)"),
         QCoreApplication::translate("mb::SimulationCatalog",
                                     "Temperature loop in Auto at a steady 56 °C; write a colder inlet temperature to test how the "
                                     "regulator rejects the disturbance."),
         QStringLiteral("temp301-cold-inlet.mbloop"), QStringLiteral("temp301.mbproj")},
    };
}

} // namespace mb
