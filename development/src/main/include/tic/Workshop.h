#pragma once
#include "tic/ForgeModel.h"
#include <optional>
#include <span>

namespace tic
{
enum class Station
{
    None,
    Forge,
    Alchemy
};
enum class Product
{
    None,
    Dagger,
    Sword,
    Heal,
    StrongHeal,
    Fortify,
    StrongFortify,
    RestoreMagicka,
    StrongRestoreMagicka,
    FortifyMagicka,
    StrongFortifyMagicka,
    RestoreStamina,
    StrongRestoreStamina,
    FortifyStamina,
    StrongFortifyStamina
};

enum class Formula : std::uint32_t
{
    Health,
    Magicka,
    Stamina,
    Count
};
struct Potion
{
    Product product;
    std::uint32_t output;
    const char* name;
};
struct FormulaData
{
    std::uint32_t first, second, liquid, alternative;
    const char* prefix;
    std::array<Potion, 4> bottles; // filter I/II, still I/II
};
const FormulaData& FormulaFor(Formula formula);
struct Recipe
{
    std::uint32_t first, count, second, output;
    const char* name;
    Formula formula{Formula::Count}; // weapons have no liquid
};
Recipe Ingredients(Product product);

struct Supplies
{
    int first{}, second{}, liquid{}, alternative{};
};
struct Payment
{
    std::uint32_t liquid{}; // exact form to charge, zero when none is available or needed
    int firstMissing{};
    bool secondMissing{}, liquidMissing{};
    bool Ready() const { return firstMissing == 0 && !secondMissing && !liquidMissing; }
};
Payment Plan(const Recipe& recipe, Supplies available);

// All coordinates are in unscaled station space, Z up and +Y away from player.
Vec3 operator+(Vec3 a, Vec3 b);
Vec3 operator-(Vec3 a, Vec3 b);
Vec3 operator*(Vec3 v, float scalar);
float Dot(Vec3 a, Vec3 b);
float Distance(Vec3 a, Vec3 b);
bool Finite(Vec3 v);
struct Hand
{
    Vec3 grip, forward{0, 1, 0}, up{0, 0, 1};
};

enum class Grips
{
    None,
    One,
    Both
};
class EntryGesture
{
  public:
    Station Update(Grips grips, float leftMinusRightHeight, float seconds);
    void Interrupt();
    bool Pending() const { return pending_ != Station::None; }

  private:
    bool latched_{true};
    Station choice_{}, pending_{};
    float held_{}, released_{};
};

// Discard and final exchange share the two action buttons with ordinary
// tool input. A held button from the previous phase must never spend items.
enum class Intent
{
    Play,
    Block,
    Warn,
    Resume,
    Clear,
    Craft,
    Practice
};
// Transient feedback only. A complete hold returns a transaction instead.
struct HoldProgress
{
    bool taking;
    int percent;
    bool operator==(const HoldProgress&) const = default;
};
class FinishInput
{
  public:
    std::optional<HoldProgress> Progress() const;
    Intent Update(bool primary, bool secondary, bool ready, float dt);
    void Interrupt() { *this = {}; }

  private:
    static constexpr float choiceSeconds = 1.0F;
    bool armed_{}, ready_{}, chord_{}, warned_{}, lastPrimary_{};
    float held_{};
};

struct Placement
{
    Vec3 base{};
    float yaw{}; // clockwise, radians
    bool reversed{};
    Vec3 StationPoint(Vec3 point) const;
    Vec3 StockPoint(Vec3 point) const;
};
MeshData StockMesh(const ForgeModel& model, Product finished = Product::None);
Placement HoldTongs(const Hand& hand, bool reversed);
Vec3 HammerFace(const Hand& hand);
bool OnAnvil(Vec3 point);
std::array<float, kSectionCount> Exposure(const ForgeState& state, const Placement& pose, float fireX);

struct Blow
{
    Vec3 local;
    float strength;
};
class Swing
{
  public:
    std::optional<Blow> Sample(const Hand& hammer, const Placement& pose, const MeshData& mesh, float dt);
    void Interrupt() { *this = {}; }

  private:
    Vec3 last_{};
    float cooldown_{};
    bool valid_{}, raised_{};
};

// Saved separately so original ForgeState v1 remains readable.
struct Work
{
    std::array<float, 6> energy{}; // heel, middle, tip on each face
    std::uint32_t reversed{}, sword{}, quenched{}, steady{}, hotHits{};
};
struct Impression
{
    bool worked{}, steady{};
    int zone{};
    float temperature{};
};
class Forging
{
  public:
    Work work{};
    bool Restore(const Work& saved);
    void Interrupt();
    Impression Record(Vec3 point, float strength, const ForgeState& state);
    bool Advance(ForgeModel& model, const Placement& pose, float fireX, float dt);
    float Progress() const;
    float Zone(int zone) const;
    int RequiredFit() const { return work.sword ? 55 : 35; }
    float Fit(const ForgeState& state) const;
    std::optional<Vec3> Gap(const ForgeState& state) const;
    bool Ready(const ForgeState& state) const;
    Product Result() const;
    float immersion{}, interval{10};
};

enum class Step : std::uint32_t
{
    Base,
    Slice,
    AddPetals,
    Crush,
    AddMeal,
    Stir,
    Scoop,
    Decant,
    Filter,
    Distil,
    Done
};
enum class Cue
{
    None,
    Pour,
    Cut,
    Pound,
    Stir,
    Scoop,
    Filter,
    Distil,
    Ready
};
struct Batch
{
    Step step{};
    float volume{}, transfer{}, winding{}, heat{}, scorch{}, time{};
    std::uint32_t slices{}, pounds{}, distilled{};
    Formula formula{}; // appended in brew record v2, v1 always used water
};
enum class FingerPose
{
    Free,
    Handle,
    Tongs,
    Vessel
};
// Physical hands. Tool and support roles swap in left-handed mode.
FingerPose FingersFor(Station station, Step step, bool finishedBlade, bool toolHand);

struct Utensil
{
    Vec3 tip{};   // spout, cutting edge, grinding end or spoon bowl
    float tilt{}; // 0 upright, 1 horizontal
};
Utensil WorkingTip(Step step, const Hand& hand);
float StrokeOffset(float previousSeconds, float currentSeconds);
inline constexpr Vec3 board{-24, -9, 2}, mortar{24, -9, 3}, sieve{-24, 13, 16}, still{24, 13, 16};
inline constexpr float fullTurn = 6.283185307F;
constexpr float CollectionTime(bool distilled)
{
    return distilled ? 5.5F : 2.0F;
}
// Fractions of one ladleful, derived from the saved batch, not a second timer.
struct Collection
{
    float funnel{}, receiver{};
};
class Brewing
{
  public:
    const Batch& State() const { return batch_; }
    static constexpr std::uint32_t recordVersion = 2;
    bool Restore(const Batch& data);
    bool RestoreRecord(std::uint32_t version, std::span<const std::byte> bytes);
    bool CycleFormula();
    void Interrupt();
    Cue Update(Utensil tool, float dt);
    float LiquidZ() const;
    Collection Levels() const;
    float Quality() const;
    Product Result() const;
    Vec3 Target() const;
    bool flowing{};

  private:
    Batch batch_{};
    Vec3 last_{};
    bool valid_{}, raised_{};
    float debounce_{}, arc_{};
    void Next(Step step);
};
} // namespace tic
