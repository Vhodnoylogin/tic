#pragma once
#include "tic/Workshop.h"
#include <string>

namespace tic
{
struct Labels
{
    bool russian{};
    bool leftHanded{};
    const char* Pick(const char* en, const char* ru) const { return russian ? ru : en; }
    const char* Name(Product product) const;
    std::string Materials(Product product, const std::optional<Payment>& payment) const;
    std::string BrewHint(const Brewing& brewing, bool headset, const std::optional<Payment>& payment = {}) const;
    std::string ForgeHint(const Forging& forging, const ForgeModel& model, const Placement& pose, float fireX,
                          bool headset) const;
    std::string ResultHint(Product product, bool headset, const std::optional<Payment>& payment = {},
                           std::optional<HoldProgress> hold = {}) const;
};

std::optional<Payment> CheckSupplies(Product product);
bool Exchange(Product product);
} // namespace tic
