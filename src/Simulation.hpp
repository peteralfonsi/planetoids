#pragma once

#include "Life.hpp"
#include "ParticlePool.hpp"
#include "Planetoid.hpp"
#include "PressureGrid.hpp"
#include "Reactions.hpp"
#include "Types.hpp"

#include <cstdint>
#include <cmath>
#include <optional>
#include <random>
#include <unordered_map>

namespace sim {

enum class TimingCategory : std::size_t {
    Powder, Liquid, Gas, Solids, Life, Pressure, Debris, Conduction, PhaseChanges, Radiation, NBody,
    Sources, Transport, Ownership, Scheduling, Other, Count
};
struct SimulationTimings {
    std::array<double,static_cast<std::size_t>(TimingCategory::Count)> ms{};
    double total=0;
};

inline constexpr double PhotonEnergyWavelength = 10000.0; // game energy * nm per photon
struct PhotonTrailPoint { float x, y; std::uint32_t tick; };
// One display particle represents a packet of identical physical photons.
// Compact 48-byte trivially-copyable layout so 400k+ in-flight photons stay cache-friendly;
// multi-segment bounce/scatter trails live in Simulation::photonTrails_ (only ~0.5% of photons).
struct Photon {
    double weight;
    float x, y, vx, vy, wavelength;
    PhotonTrailPoint trailStart;
    std::uint32_t id = 0;
    std::uint8_t hasTrail = 0;
    std::uint8_t isNeutron = 0;      // 1 = Cyan Neutron (moves slower than photons, transmutes absorbing elements)
    std::int8_t  neutronDelta = 0;   // Fixed element-ID shift (+-1..+-5) determined at Neutron creation
    std::uint8_t neutronCharges = 0; // Remaining transmutation charges (5..20) before Neutron is absorbed
    double energy() const { return weight * PhotonEnergyWavelength / double(wavelength); }
    double waterTemperatureRise() const {
        return energy()/(double(properties(Material::Water).density)*thermalProperties(Material::Water).specificHeat);
    }
};
static_assert(sizeof(Photon) == 48, "Photon must remain a compact 48-byte struct");

class Simulation {
public:
    // Each simulated photon is one drawable pixel carrying a bundle of photons.
    static constexpr std::size_t MaxPhotonPixels = 1000000;
    static constexpr int WorldWidth = 512;
    static constexpr int WorldHeight = 512;

    explicit Simulation(int width = WorldWidth, int height = WorldHeight);

    void step();
    bool spawnPhoton(int x,int y,double vx,double vy,double wavelength,double weight=1);
    bool spawnNeutron(int x,int y,double vx,double vy,int delta=0,int charges=0);
    bool spawnConfiguredNeutron(int x,int y,double vx,double vy);
    int  neutronDispenserCharges() const { return neutronDispenserCharges_; }
    bool neutronDispenserFixed() const { return neutronDispenserFixed_; }
    int  neutronDispenserValue() const { return neutronDispenserValue_; }
    void setNeutronDispenserConfig(int charges, bool fixed, int value) {
        neutronDispenserCharges_ = std::clamp(charges, 1, 100);
        neutronDispenserFixed_ = fixed;
        neutronDispenserValue_ = fixed
            ? (value == 0 ? 1 : std::clamp(value, -50, 50))
            : std::clamp(std::abs(value), 1, 50);
    }
    int  neutroniumCharges() const { return neutroniumCharges_; }
    bool neutroniumFixed() const { return neutroniumFixed_; }
    int  neutroniumValue() const { return neutroniumValue_; }
    void setNeutroniumConfig(int charges, bool fixed, int value) {
        neutroniumCharges_ = std::clamp(charges, 0, 100); // 0 = random 20-50 default
        neutroniumFixed_ = fixed;
        neutroniumValue_ = fixed
            ? (value == 0 ? 1 : std::clamp(value, -50, 50))
            : std::clamp(std::abs(value), 1, 50);
    }
    const std::vector<Photon>& photons() const { return photons_; }
    const std::vector<PhotonTrailPoint>* photonTrail(std::uint32_t id) const {
        const auto it = photonTrails_.find(id);
        return it != photonTrails_.end() ? &it->second : nullptr;
    }
    const PressureGrid& pressure() const { return pressure_; }
    void addPressure(int x, int y, float delta) { pressure_.addPressure(x, y, delta); }
    void addVelocity(int x, int y, float dvx, float dvy) { pressure_.addVelocity(x, y, dvx, dvy); }
    const Photon* photonAt(int x,int y) const;
    std::size_t photonCountAt(int x,int y) const;
    std::uint64_t radiationTick() const { return radiationTick_; }
    bool erasePhotonAt(int x,int y);
    std::size_t erasePhotonsInRadius(int cx, int cy, int radius);
    void setRadiationEnabled(bool value) { settings_.radiationEnabled=value; }
    void setRadiationStrength(int value) { settings_.radiationStrength=std::clamp(value,0,2000000); }
    void setPacketEnergyMilli(int value) { settings_.packetEnergyMilli=std::clamp(value,1,1000000); }
    void setPhotonSpeed(int value) { settings_.photonSpeed=std::clamp(value,1,16); }
    void setPhotonWavelength(double value) {
        if(std::isfinite(value)) settings_.photonWavelength=std::clamp(value,.001,100000.);
    }
    void advanceRadiation();
    double bremsstrahliteWeight() const { return bremsstrahliteWeight_; }
    void setBremsstrahliteWeight(double value) { if(std::isfinite(value)) bremsstrahliteWeight_=std::clamp(value,.000001,1e9); }
    int spongeCapacity() const { return spongeCapacity_; }
    void setSpongeCapacity(int value) { spongeCapacity_ = std::clamp(value, 1, 40); }
    double phosphorWavelength() const { return phosphorWavelength_; }
    void setPhosphorWavelength(double value) { if(std::isfinite(value)) phosphorWavelength_ = std::clamp(value, 100.0, 5000.0); }
    double phosphorWeight() const { return phosphorWeight_; }
    void setPhosphorWeight(double value) { if(std::isfinite(value)) phosphorWeight_ = std::clamp(value, 1.0, 1e6); }
    void setProfiling(bool enabled) { profilingEnabled_=enabled; }
    const SimulationTimings& timings() const { return timings_; }
    bool setTemperature(int x,int y,float celsius);
    void addHeat(int x,int y,float celsius);
    void setHeatConductivityScale(double value) { settings_.heatConductivityScale=std::clamp(value,0.0,.5); }
    void conductHeat();
    void setHeatInterval(int ticks) { settings_.heatInterval=std::clamp(ticks,1,60); }
    void setHeatDeadbandMilli(int value) { settings_.heatDeadbandMilli=std::clamp(value,0,1000); }
    void setImpactHeating(int value) { settings_.impactHeating=std::clamp(value,0,50000); }
    void setPressureCoupling(int value) { settings_.pressureCoupling=std::clamp(value,0,500); }
    void setSurfaceCoolingRadius(int value) { settings_.surfaceCoolingRadius=std::clamp(value,0,8); }
    void setTrappedSubsurfacePressure(int value) {
        settings_.trappedSubsurfacePressure = std::clamp(value, 0, 1);
        pressure_.setTrappedSubsurface(settings_.trappedSubsurfacePressure != 0);
    }
    void updatePhases();
    std::uint64_t thermalRevision() const { return thermalRevision_; }
    std::uint64_t visualRevision() const { return visualRevision_; }
    double thermalMilliseconds() const { return thermalMilliseconds_; }
    double phaseMilliseconds() const { return phaseMilliseconds_; }
    std::size_t scheduledCount() const { return scheduled_.size(); }
    void setRails(const std::vector<Rail>& paths);
    void setGravityTool(int x, int y, int radius, int sign);
    void pushTool(Vec2 cursor, int radius);
    const GravityField& field() const { return planetoid_.field; }
    FieldSample gravityAt(float x, float y) const {
        auto s = field().sample(x, y, planetoid_.gravityCenter);
        if (!vacuumFields_.empty() && s.strength > 0.0f) {
            applyVacuumGravity(s, x, y);
        }
        return s;
    }
    void clear();
    void seedFlyby();
    void seedAccretion();
    void seedOrbit();
    void stopTool(Vec2 cursor, int radius);
    bool orbit(GravityGrid& moon, GravityGrid& primary);
    static float starstuffTargetTemp(int componentSize);
    Vec2 debrisAcceleration(float x,float y,int* dominant=nullptr) const;
    void clearSpace();
    bool selfGravity() const { return natural_; }
    void setMassResponse(int n) { settings_.massResponse = std::clamp(n,1,240); }
    void setMergerDelay(int n) { settings_.mergerDelay = std::clamp(n,12,240); }
    void setMergeRadiusPercent(int n) { settings_.mergeRadiusPercent = std::clamp(n,1,200); }
    void setContactWidth(int n) { settings_.contactWidth = std::clamp(n,1,48); }
    void setCenterResponse(int n) { settings_.centerResponse = std::clamp(n,1,24); }
    void setFormationMass(int n) { settings_.formationMass = std::clamp(n,100,5000); }
    void setGravityRadius(int n) { settings_.gravityRadius = std::clamp(n,32,1024); }
    void setDriftPercent(int n) { settings_.driftPercent = std::clamp(n,0,100); }
    void seedCenter();
    const GravityGrid* source(ParticleHandle h) const;
    float particleMass(ParticleHandle h) const;
    bool configureSource(ParticleHandle h, float mass, Cell velocity);
    void seedDemo(bool allMaterials = false);

    static constexpr int ChroniteFieldRadius = 150;
    struct ChroniteField {
        int x = 0, y = 0;
        int radius = ChroniteFieldRadius;
        float scale = 50.0f;
        float baseScale = 50.0f;
        bool useGcm = false;
        bool radiationOnly = false;
        ParticleHandle handle = 0;
    };
    float chroniteDefaultScale() const { return chroniteDefaultScale_; }
    void setChroniteDefaultScale(float s) { chroniteDefaultScale_ = std::clamp(s, 0.01f, 10000.0f); }
    bool chroniteDefaultUseGcm() const { return chroniteDefaultUseGcm_; }
    void setChroniteDefaultUseGcm(bool v) { chroniteDefaultUseGcm_ = v; }
    bool chroniteDefaultRadiationOnly() const { return chroniteDefaultRadiationOnly_; }
    void setChroniteDefaultRadiationOnly(bool v) { chroniteDefaultRadiationOnly_ = v; }
    float chroniteScaleOf(ParticleHandle h) const;
    bool chroniteUseGcmOf(ParticleHandle h) const;
    bool chroniteRadiationOnlyOf(ParticleHandle h) const;
    bool setChroniteScaleAt(int x, int y, float s);
    bool setChroniteUseGcmAt(int x, int y, bool useGcm);
    bool setChroniteRadiationOnlyAt(int x, int y, bool radOnly);
    float globalChroniteMultiplier() const;
    bool hasChronite() const { return !chroniteFields_.empty(); }
    const std::vector<ChroniteField>& chroniteFields() const { return chroniteFields_; }
    float timeScaleAt(int x, int y, bool forRadiation = true) const {
        if (chroniteFields_.empty() && vacuumFields_.empty()) return 1.0f;
        float best = 1.0f;
        bool hit = false;
        for (const auto& f : chroniteFields_) {
            if (!forRadiation && f.radiationOnly) continue;
            const int dx = x - f.x, dy = y - f.y;
            if (dx * dx + dy * dy <= f.radius * f.radius) {
                if (!hit) { best = f.scale; hit = true; }
                else best = (f.scale >= 1.0f && best >= 1.0f) ? std::max(best, f.scale)
                          : (f.scale < 1.0f && best < 1.0f)   ? std::min(best, f.scale)
                          : std::max(best, f.scale);
            }
        }
        if (!vacuumFields_.empty()) {
            const std::uint32_t vl = vacuumLawsAt(float(x) + 0.5f, float(y) + 0.5f);
            if (vl & VacuumSlowMo) best *= 0.25f;
            else if (vl & VacuumFastMo) best *= 3.0f;
        }
        return best;
    }
    bool spawn(Material material, int x, int y, std::uint32_t seed = 0, Material origin = {});
    void registerRadioactive(ParticleHandle handle);
    bool spawnFused(Material material, int x, int y, std::uint32_t seed = 0, Material origin = {});
    bool spawnBubble(int cx, int cy, int radius = 7, Material material = Material::Soap);
    void displaceFreeGasAt(int x, int y, Material incoming = {});
    bool fuseExisting(int x, int y);
    void detachFromSolidGroup(ParticleHandle handle, Particle& particle);
    void detachFromMembrane(ParticleHandle handle, Particle& particle);
    const std::vector<ParticleHandle>& strangeletHandles() const { return strangeletHandles_; }
    const std::vector<ParticleHandle>& blackHoleHandles() const { return blackHoleHandles_; }
    const std::vector<ParticleHandle>& whiteHoleHandles() const { return whiteHoleHandles_; }
    // False Vacuum Decay (0.31.5 / 0.31.6): expanding bubble that rewrites local physics laws inside its radius.
    enum VacuumLawBits : std::uint32_t {
        VacuumLiquefyTerrain    = 1U << 0,  // Powders behave like sloshing liquids
        VacuumSolidifyFluids    = 1U << 1,  // Liquids behave like high-angle powders
        VacuumInvertedGravity   = 1U << 2,  // Local gravity flips sign (-gx, -gy)
        VacuumVortexGravity     = 1U << 3,  // Outward-swirling vortex gravity
        VacuumScrambledPhases   = 1U << 4,  // Scrambled melting/boiling points & phase products
        VacuumPhotonShift       = 1U << 5,  // Photons blueshift (capped at 1.5nm low X-ray) or redshift
        VacuumSquareGravity     = 1U << 6,  // Snap gravity to cardinal axes -> square planets
        VacuumQuadrupoleGravity = 1U << 7,  // Pull along one axis, push along perpendicular -> dumbbells
        VacuumSpringGravity     = 1U << 8,  // Positive radial exponent (stronger farther out, clamped)
        VacuumAntiBuoyancy      = 1U << 9,  // Inverted density sorting (iron floats, water/gas sinks)
        VacuumInvertedHeat      = 1U << 10, // Maxwell's Demon: heat flows cold -> hot
        VacuumElementRemap      = 1U << 11, // 10-element wavefront transmutation
        VacuumSlowMo            = 1U << 12, // 0.25x local Chronite & pixel physics
        VacuumFastMo            = 1U << 13, // 3.0x local Chronite & boosted pixel physics
        VacuumAxisConstrain     = 1U << 14, // Constrain powders or liquids to radial-only or tangential-only
        VacuumSnowglobe         = 1U << 15, // Reflective optical bubble wall traps photons inside
        VacuumLiquidLight       = 1U << 16, // Photons clamp >= red (630nm) and pool like a glowing liquid!
        VacuumSelfRepel         = 1U << 17, // Liquids & powders repel each other within ~3 px -> sparse lattice
        VacuumHeatDiode         = 1U << 18, // Heat flows only in one cardinal direction (U/D/L/R)
        VacuumCheckerGravity    = 1U << 19, // 16x16 checkerboard gravity sign flip -> floating polka-dot droplets
        VacuumPopcorn           = 1U << 20, // Super-elastic bouncing off surfaces -> chaotic popcorn machine
        VacuumElementDrift      = 1U << 21, // Unstable elements decay (-1) or ascend (+1) element IDs over time
        VacuumZeroGravity       = 1U << 22, // Gravity turns completely off inside the bubble
        VacuumGameOfLife        = 1U << 23, // Conway's Game of Life (B3/S23) on non-gas matter inside the bubble!
        VacuumInvertColors      = 1U << 24, // Visual-only: hardware color inversion (including background!)
        VacuumCirclePixels      = 1U << 25, // Visual-only: pixels render as crisp circles inside the bubble!
        VacuumRainbow           = 1U << 26, // Visual-only: cycling psychedelic rainbow tint inside the bubble!
        VacuumTurbulence        = 1U << 27, // Chaotic miniature hurricane pressure gusts inside the bubble!
        VacuumSpontaneousLife   = 1U << 28, // Spontaneous abiogenesis: random seeds/glitter sprout on surfaces!
        VacuumColorSort         = 1U << 29, // Pixels sort themselves by perceptual color along a random axis!
    };
    struct VacuumField {
        ParticleHandle handle = 0;
        int x = 0, y = 0;
        float radius = 2.0f;
        float maxRadius = 120.0f;
        bool unlimited = false;
        bool photonRedshift = false;
        bool quadRotate = false;
        bool constrainLiquids = false;
        bool constrainTangential = false;
        bool driftUp = false; // for VacuumElementDrift: false = decay (-1), true = ascend (+1)
        std::uint8_t heatDir = 0; // 0=+x, 1=-x, 2=+y, 3=-y for VacuumHeatDiode
        std::int8_t sortDx = 1;   // Random axis for VacuumColorSort
        std::int8_t sortDy = 0;
        std::uint32_t laws = 0;
        std::uint32_t seed = 0;
        std::array<std::pair<Material, Material>, 10> remapTable{};
    };
    const std::vector<VacuumField>& vacuumFields() const { return vacuumFields_; }
    float defaultVacuumRange() const { return defaultVacuumRange_; }
    void setDefaultVacuumRange(float r) { defaultVacuumRange_ = std::clamp(r, 20.0f, 4000.0f); }
    bool defaultVacuumUnlimited() const { return defaultVacuumUnlimited_; }
    void setDefaultVacuumUnlimited(bool u) { defaultVacuumUnlimited_ = u; }
    std::uint32_t defaultVacuumLaws() const { return defaultVacuumLaws_; }
    void setDefaultVacuumLaws(std::uint32_t laws) { defaultVacuumLaws_ = laws; }
    bool spawnVacuumSeed(int x, int y, float maxRadius, bool unlimited, std::uint32_t forcedLaws = 0);
    std::uint32_t vacuumLawsAt(float wx, float wy, const VacuumField** outField = nullptr) const;
    void applyVacuumGravity(FieldSample& s, float wx, float wy) const;
    static std::string vacuumLawsLabel(std::uint32_t laws);
    float defaultBlackHoleMass() const { return defaultBlackHoleMass_; }
    void setDefaultBlackHoleMass(float m) { defaultBlackHoleMass_ = std::clamp(m, 100.0f, 1e7f); }
    bool defaultBlackHoleSpaghettify() const { return defaultBlackHoleSpaghettify_; }
    void setDefaultBlackHoleSpaghettify(bool v) { defaultBlackHoleSpaghettify_ = v; }
    float defaultWhiteHoleMass() const { return defaultWhiteHoleMass_; }
    void setDefaultWhiteHoleMass(float m) { defaultWhiteHoleMass_ = std::clamp(std::abs(m), 100.0f, 1e7f); }
    bool spawnBlackHole(int x, int y, float mass, bool spaghettify);
    bool spawnWhiteHole(int x, int y, float mass);
    bool isInsideWhiteHoleHorizon(int x, int y) const;
    std::uint64_t singularityBodyAt(float wx, float wy, bool* outIsWhite = nullptr) const;
    bool linkWormhole(std::uint64_t bhBody, std::uint64_t whBody);
    bool linkWormholeByName(std::uint64_t bodyId, const std::string& partnerName);
    void unlinkWormhole(std::uint64_t bodyId);
    bool setBlackHoleSpaghettify(std::uint64_t bodyId, bool enabled);
    std::size_t membraneCount() const { return membranes_.size(); }
    bool spawnOrganism(SpeciesId species, int x, int y, bool fullGrown = true);
    std::size_t organismCount() const { return organisms_.size(); }
    bool spawnAnimal(SpeciesId species, int x, int y, bool adult = false);
    std::size_t animalCount() const { return animals_.size(); }
    std::vector<AnimalRenderInfo> animalRenderList() const;
    std::optional<AnimalInspectInfo> inspectAnimal(std::uint32_t id) const;
    std::uint32_t animalAt(float wx, float wy) const;
    bool photosynthesisEnabled(SpeciesId sp) const {
        const auto idx = static_cast<std::size_t>(sp);
        return idx < speciesPhotosynth_.size() && speciesPhotosynth_[idx];
    }
    void setPhotosynthesisEnabled(SpeciesId sp, bool enabled) {
        const auto idx = static_cast<std::size_t>(sp);
        if (idx < speciesPhotosynth_.size()) speciesPhotosynth_[idx] = enabled;
    }
    std::optional<OrganismInspectInfo> inspectOrganism(std::uint32_t id) const;
    struct CoralAura { float x = 0.0f, y = 0.0f; std::uint32_t id = 0; };
    std::vector<CoralAura> flareCoralAuras() const;
    std::optional<SeedInspectInfo> inspectSeed(int x, int y) const;
    static constexpr std::uint64_t BodyLifeSampleInterval = 120;
    const std::vector<BodyLifeSample>* bodyLifeHistory(std::uint64_t bodyId) const {
        const auto it = bodyLifeHistory_.find(bodyId);
        return it != bodyLifeHistory_.end() ? &it->second : nullptr;
    }
    const std::vector<MigrationEvent>& migrations() const { return migrations_; }
    const std::vector<EvolutionEvent>& evolutionEvents() const { return evolutionEvents_; }

    enum class HistoryCategory : std::uint8_t {
        Life = 0,     // Germination, migration arrival, extinction, mass extinction, evolution
        Climate = 1,  // Temp swings, ocean transitions, atmosphere shifts, volcanic eruptions
        Cosmic = 2,   // Formation, impacts, mergers, orbital capture/escape
        Hazard = 3,   // Hazardous elements, explosives, gamma/X-ray bursts, BH, vacuum decay, strangelets, antimatter
    };
    struct HistoryEvent {
        std::uint64_t tick = 0;
        std::uint64_t lastTick = 0;
        std::uint64_t bodyId = 0; // 0 = Deep Space / global
        std::string bodyName;
        HistoryCategory category = HistoryCategory::Cosmic;
        std::string tag;
        std::string headline;
        int count = 1;
        float worldX = 0.0f, worldY = 0.0f;
        std::unordered_map<std::string, int> subCounts;
    };
    const std::vector<HistoryEvent>& history() const { return history_; }
    std::string bodyNameForId(std::uint64_t bodyId) const;
    void recordHistory(std::uint64_t bodyId, HistoryCategory category, const std::string& tag,
                       const std::string& headline, float wx, float wy,
                       int bundleWindow = 0, const std::string& bundlePrefix = {},
                       const std::string& subLabel = {});
    void recordBodyDeath(std::uint64_t bodyId, SpeciesId species, const std::string& cause);
    void recordPlayerDispense(int wx, int wy, Material mat, SpeciesId directSpecies = SpeciesId::None);
    std::uint64_t exclusiveBodyAt(int x, int y) const;
    struct MembraneRenderInfo {
        float cx, cy, rx, ry, angle;
        int age;
        std::uint32_t id;
        Material material;
    };
    std::vector<MembraneRenderInfo> membraneRenderList() const;
    void setSolidClusterVelocity(std::uint32_t groupId, float vx, float vy);
    void triggerReaction(ParticleHandle handle, int reactionId, int delayTicks = 0);
    std::size_t solidClusterCount() const { return solidClusters_.size(); }
    static constexpr int MaxSolidClusterSize = 512;
    bool mixPair(int x, int y, int nx, int ny);
    bool eraseAt(int x, int y, bool triggerDiscovery = true);
    std::size_t eraseConnected(int x,int y);

    const Planetoid& planetoid() const { return planetoid_; }
    Planetoid& planetoid() { return planetoid_; }
    const ParticlePool& particles() const { return particles_; }
    ParticlePool& particles() { return particles_; }

    void restoreDefaults() {
        settings_ = SimulationSettings{};
        pressure_.setTrappedSubsurface(false);
    }
    const SimulationSettings& settings() const { return settings_; }
    void setLiquidDelay(int ticks) { settings_.liquidDelay = std::clamp(ticks, 0, MaxDelay); }
    void setPowderSwapInterval(int ticks) { settings_.powderSwapInterval = std::clamp(ticks, 0, MaxDelay); }
    void setPowderFriction(int percent) { settings_.powderFriction = std::clamp(percent, 0, 100); }
    void setPowderSearchDistance(int cells) { settings_.powderSearchDistance = std::clamp(cells, 0, 12); }
    void setPowderExitWeight(int percent) { settings_.powderExitWeight = std::clamp(percent, 0, 100); }
    void setLiquidSearchDistance(int distance) {
        settings_.liquidSearchDistance = clampLiquidSearchDistance(distance);
    }

    std::size_t particleCount() const { return particles_.liveCount(); }
    std::size_t allocatedChunkCount() const { return planetoid_.grid.allocatedChunkCount(); }
    std::uint64_t tickCount() const { return tickCount_; }
    void resetTickCount() { tickCount_ = 0; clearTick_ = 0; }
    void setSeed(std::uint32_t seed) { rng_.seed(seed); radiationRng_.seed(seed ^ 0x5835a1U); gcmSeed_ = seed; }
    bool randomNames() const { return randomNames_; }
    void setRandomNames(bool enabled) {
        if(enabled==randomNames_) return;
        randomNames_=enabled;
        for(auto& g:planetoid_.field.grids)
            if(g.natural() && !g.renamed) g.name.swap(g.alternateName);
    }
    bool placePlanetoid(int x, int y);
    int spawnMeteorShower(Vec2 start, Vec2 direction, int count);
    bool spawnComet(Vec2 start, Vec2 direction);
    bool spawnBoulder(int x, int y, Material material = {}, int size = 3);
    bool spawnCrystal(int x, int y, Material material = {}, int size = 9);
    bool spawnMechanism(int x, int y, std::uint32_t seed = 0, int kind = -1);
    void seedMechanisms(std::uint32_t seed = 0);
    enum class EcosystemArchetype : std::uint8_t {
        TemperateForest = 0,
        OceanicKelpReef,
        FermentationBog,
        RustCoreForge,
        SulfurCaldera,
        CryoAmmoniaTundra,
        MethanogenGreenhouse,
        ChlorineEmeraldGarden,
        GeothermalDeepVine,
        DaisyClimateWorld,
        SoapyMoldMarsh,
        FungalWoodland,
        BurrowerKarst,
        CarbonateAlkalineSea,
        Count
    };
    static const char* ecosystemArchetypeName(EcosystemArchetype kind) {
        static constexpr const char* Names[] = {
            "Temperate Forest", "Oceanic Kelp Reef", "Fermentation Bog", "Rust Core Forge",
            "Sulfur Caldera", "Cryo-Ammonia Tundra", "Methanogen Greenhouse", "Chlorine Emerald Garden",
            "Geothermal Deep-Vine", "Daisy Climate World", "Soapy Mold Marsh", "Fungal Woodland",
            "Burrower Karst", "Carbonate Alkaline Sea"
        };
        const auto idx = static_cast<std::size_t>(kind);
        return (idx < std::size(Names)) ? Names[idx] : "Unknown";
    }
    void spawnEcosystemPlanetoid(EcosystemArchetype kind, Cell center, std::uint32_t seed, bool wide = true, bool seedLife = true);
    void sprinkleAsteroidsAndComets(std::mt19937& gen, bool allowAntimatter = false);
    void seedPlanetoids(std::uint32_t seed=0);
    void seedLivingPlanetoids(std::uint32_t seed=0);
    void seedEden(std::uint32_t seed=0);
    void seedEcosystems(std::uint32_t seed=0);
    void seedVolcanicWorld(std::uint32_t seed=0);
    struct ExplosiveFlash {
        float x = 0.0f, y = 0.0f;
        int age = 0, maxAge = 12;
        float radius = 14.0f;
        std::uint8_t kind = 0; // 0 = DEST 4-pointed beam, 1 = Flashbang burst, 2 = Firework pop halo
        std::uint16_t hue = 0;
    };
    const std::vector<ExplosiveFlash>& explosiveFlashes() const { return explosiveFlashes_; }

    struct LightningSegment {
        float x0 = 0.0f, y0 = 0.0f, x1 = 0.0f, y1 = 0.0f;
        std::uint8_t depth = 0;  // 0 = main channel, 1 = primary fork, 2 = fine twig
        std::uint8_t step = 0;   // stepped-leader reveal tick (0..leaderSteps-1)
        bool active = true;      // false if trimmed when main trunk struck solid matter
    };
    struct LightningBolt {
        std::vector<LightningSegment> segments;
        int age = 0;
        int leaderSteps = 4;     // ticks to grow from source -> tips
        int maxAge = 15;         // total visual flash lifetime
        float intensity = 1.0f;  // 1.0 = full bolt, ~0.35 = gentle cloud lightning
        float impactX = 0.0f, impactY = 0.0f;
        bool hasImpact = false;
        bool noPressure = false;
        std::uint32_t sourceSolidGroup = 0;
    };
    bool spawnLightningBolt(int x, int y, int brushRadius = 10,
                            float targetX = -1.0f, float targetY = -1.0f,
                            float intensity = 1.0f, bool noPressure = false,
                            std::uint32_t sourceSolidGroup = 0);
    const std::vector<LightningBolt>& lightningBolts() const { return lightningBolts_; }
    bool injectSpark(int x, int y, float strength = -1.0f);
    float sparkDefaultStrength() const { return sparkDefaultStrength_; }
    void setSparkDefaultStrength(float s) { sparkDefaultStrength_ = std::clamp(s, 10.0f, 500.0f); }
    const std::vector<ParticleHandle>& activeSparkHandles() const { return activeSparkHandles_; }

    // 0.36.2 Electrical Doodad configs (dispenser defaults + in-world inspection/editing + LINK tool)
    struct EmitterConfig {
        bool neutronMode = false;
        float wavelength = 530.0f;
        float packets = 12.0f;
        float angleDeg = -90.0f;
        bool trackSolar = false;
        ParticleHandle targetSolar = 0;
    };
    struct TempSensorConfig {
        float threshold = 100.0f;
        bool triggerBelow = false;
    };
    struct BeaconPulse {
        float x = 0.0f, y = 0.0f;
        bool repel = false;
        int ttl = 0;
    };
    struct SanctuaryField {
        float x = 0.0f, y = 0.0f;
        float radius = 48.0f;
        int power = 0; // 1800 max; >900 steady, 1..900 flickering, 0 off
    };
    static constexpr int SanctuaryMaxPower = 1800;     // 20x Battery cycle (90 ticks)
    static constexpr int SanctuaryFlickerPower = 900;  // 10x Battery cycle
    bool inActiveSanctuary(int x, int y) const;
    const std::vector<SanctuaryField>& sanctuaryFields() const { return sanctuaryFields_; }
    bool toggleSwitchAt(int x, int y);
    bool chargePhosphorAt(int x, int y, double energy);
    bool setBatteryPhaseAt(int x, int y, int phase);
    const EmitterConfig& defaultEmitterConfig() const { return defaultEmitterConfig_; }
    void setDefaultEmitterConfig(const EmitterConfig& c) {
        defaultEmitterConfig_ = c;
        defaultEmitterConfig_.wavelength = std::clamp(c.wavelength, 0.1f, 50000.0f);
        defaultEmitterConfig_.packets = std::clamp(c.packets, 0.1f, 1e6f);
    }
    EmitterConfig emitterConfigAt(int x, int y) const;
    bool setEmitterConfigAt(int x, int y, const EmitterConfig& c);
    bool linkEmitterToSolar(int ex, int ey, int sx, int sy);
    const TempSensorConfig& defaultTempSensorConfig() const { return defaultTempSensorConfig_; }
    void setDefaultTempSensorConfig(const TempSensorConfig& c) {
        defaultTempSensorConfig_ = c;
        defaultTempSensorConfig_.threshold = std::clamp(c.threshold, -273.0f, 9000.0f);
    }
    TempSensorConfig tempSensorConfigAt(int x, int y) const;
    bool setTempSensorConfigAt(int x, int y, const TempSensorConfig& c);
    bool defaultBeaconRepel() const { return defaultBeaconRepel_; }
    void setDefaultBeaconRepel(bool r) { defaultBeaconRepel_ = r; }
    bool setBeaconRepelAt(int x, int y, bool r);
    bool defaultPeltierCool() const { return defaultPeltierCool_; }
    void setDefaultPeltierCool(bool c) { defaultPeltierCool_ = c; }
    bool setPeltierCoolAt(int x, int y, bool c);
    int defaultThrusterAngle() const { return defaultThrusterAngle_; }
    void setDefaultThrusterAngle(int deg) { defaultThrusterAngle_ = (deg < 0) ? -1 : (deg % 360); }
    bool setThrusterAngleAt(int x, int y, int deg);
    const std::vector<BeaconPulse>& beaconPulses() const { return beaconPulses_; }
    const std::unordered_map<ParticleHandle, EmitterConfig>& emitterConfigs() const { return emitterConfigs_; }
    bool hasActiveFireworks() const { return hasActiveFireworks_; }
    void setBrimstoneParams(float targetTemp, float heatRate, float pressureStrength, int pressureInterval) {
        brimstoneTargetTemp_ = targetTemp;
        brimstoneHeatRate_ = heatRate;
        brimstonePressureStrength_ = pressureStrength;
        brimstonePressureInterval_ = std::max(10, pressureInterval);
    }
    void seedDaisyworld(std::uint32_t seed=0);
    void seedSunChronite(std::uint32_t seed=0);
    void seedGasGiant(std::uint32_t seed=0);

private:
    Planetoid planetoid_;
    PressureGrid pressure_;
    std::vector<Photon> photons_;
    std::unordered_map<std::uint32_t, std::vector<PhotonTrailPoint>> photonTrails_;
    std::vector<ParticleHandle> radioactiveHandles_;
    std::vector<ParticleHandle> strangeletHandles_;
    std::vector<ParticleHandle> blackHoleHandles_;
    std::vector<ParticleHandle> whiteHoleHandles_;
    std::vector<ParticleHandle> chroniteHandles_;
    std::vector<ParticleHandle> brimstoneHandles_;
    std::vector<ParticleHandle> plutoniumHandles_;
    std::vector<ParticleHandle> neutroniumHandles_;
    std::vector<ParticleHandle> starstuffHandles_;
    std::vector<ParticleHandle> lightningHandles_;
    std::vector<LightningBolt>  lightningBolts_;
    std::vector<ParticleHandle> activeSparkHandles_;
    std::vector<ParticleHandle> batteryHandles_;
    std::vector<ParticleHandle> electrodeHandles_;
    std::vector<ParticleHandle> pressurePlateHandles_;
    std::vector<ParticleHandle> solarCellHandles_;
    std::vector<ParticleHandle> tempSensorHandles_;
    std::vector<ParticleHandle> sanctuaryHandles_;
    std::vector<SanctuaryField> sanctuaryFields_;
    std::vector<BeaconPulse>    beaconPulses_;
    std::unordered_map<ParticleHandle, EmitterConfig> emitterConfigs_;
    std::unordered_map<ParticleHandle, TempSensorConfig> tempSensorConfigs_;
    EmitterConfig defaultEmitterConfig_{};
    TempSensorConfig defaultTempSensorConfig_{};
    bool defaultBeaconRepel_ = false;
    bool defaultPeltierCool_ = false;
    int defaultThrusterAngle_ = -1; // -1 = auto outward
    float sparkDefaultStrength_ = 100.0f;
    std::uint64_t lastCloudLightningTick_ = 0;
    int  neutronDispenserCharges_ = 12;
    bool neutronDispenserFixed_ = false;
    int  neutronDispenserValue_ = 5;
    int  neutroniumCharges_ = 0; // 0 = random 20-50 charges per emitted neutron
    bool neutroniumFixed_ = false;
    int  neutroniumValue_ = 15;
    float brimstoneTargetTemp_ = 3200.0f;
    float brimstoneHeatRate_ = 65.0f;
    float brimstonePressureStrength_ = 11.0f;
    int brimstonePressureInterval_ = 8500; // mean dormancy ticks between coordinated pocket eruptions
    void updateBrimstone();
    bool fissionPlutonium(ParticleHandle h);
    void updatePlutonium();
    int  sampleWeightedNeutronDelta(int maxRange);
    bool decayNeutronium(ParticleHandle h);
    void updateNeutronium();
    void updateStarstuff();
    void triggerSupernova(const std::vector<ParticleHandle>& starPixels);
    void updateLightning();
    void updateSparks();
    bool triggerExplosiveBySpark(ParticleHandle handle, Particle& particle);
    std::vector<VacuumField> vacuumFields_;
    float defaultVacuumRange_ = 120.0f;
    bool defaultVacuumUnlimited_ = false;
    std::uint32_t defaultVacuumLaws_ = 0; // 0 = random roll on spawn
    void updateVacuumFields();
    float defaultBlackHoleMass_ = 1000.0f;
    bool defaultBlackHoleSpaghettify_ = true;
    float defaultWhiteHoleMass_ = 1000.0f;
    void unfusePlanetoidSolids(int ownerId);
    bool tryAnnihilate(ParticleHandle handle, Particle& particle);
    void updateStrangelets();
    void updateSingularities();
    std::vector<ChroniteField> chroniteFields_;
    float chroniteDefaultScale_ = 250.0f;
    bool chroniteDefaultUseGcm_ = false;
    bool chroniteDefaultRadiationOnly_ = false;
    std::uint32_t gcmSeed_ = 1337U;
    void refreshChroniteFields();
    double bremsstrahliteWeight_=1.;
    int spongeCapacity_ = 15;
    double phosphorWavelength_ = 530.0; // Default green emission (nm)
    double phosphorWeight_ = 25.0;      // Default packet count per emission
    std::unordered_map<ParticleHandle, double> phosphorEnergy_;
    void emitRadioactive();
    void consumeEmission(ParticleHandle h);
    std::uint64_t radiationTick_ = 0;
    std::uint32_t nextPhotonId_ = 0;
    std::mt19937 radiationRng_{0x5835a1U};
    void emitRadiation();
    bool profilingEnabled_=false;
    SimulationTimings timings_{};
    double thermalMilliseconds_ = 0, phaseMilliseconds_ = 0;
    std::uint64_t thermalRevision_ = 0;
    std::uint64_t lastPhaseRevision_ = 0;
    std::uint64_t visualRevision_ = 0;
    bool thermalActive_ = false;
    bool hasLava_ = false;
    int gasCountCache_ = 0;
    bool inPureGasChunk_ = false;
    int activeGasStride_ = 1;
    void conductHeatScheduled();
    void prepareThermalCoefficients(int interval);
    static constexpr int ThermalOffset=-MinMaterialId;
    static constexpr int ThermalTypes=MaterialCount+ThermalOffset;
    std::array<double,ThermalTypes> thermalCapacity_{};
    std::array<double,ThermalTypes*ThermalTypes> thermalCoefficient_{};
    std::unordered_map<std::uint64_t,double> mixedThermalCoefficient_;
    double thermalPairCoefficient(const Particle& a,const Particle& b,int ia,int ib,int interval);
    bool exchangeHeat(Particle& a,Particle& b,int interval,double timeScale=1.0);
    double cachedConductivity_=-1;
    int cachedHeatInterval_=0;
    bool natural_ = false;
    bool randomNames_ = true;
    std::mt19937 nameRng_{std::random_device{}()};
    std::uint64_t nextBody_ = 1;
    std::uint64_t pushedBody_ = 0;
    Vec2 lastPush_{};
    bool tracking_ = false;
    bool discoveryPending_ = false;
    void advanceSources();
    std::uint64_t sampledRevision_ = 0;
    void updateSources();
    void updateDrift();
    bool heatGridContacts();
    void applyPressureToMatter();
    void detonateBomb(ParticleHandle handle, Particle& particle);
    bool updateNova(ParticleHandle handle, Particle& particle, bool forceTrigger = false);
    bool updateQuake(ParticleHandle handle, Particle& particle, bool forceTrigger = false);
    bool updateFrost(ParticleHandle handle, Particle& particle, bool forceTrigger = false);
    bool updateDest(ParticleHandle handle, Particle& particle);
    bool updateFireworks(ParticleHandle handle, Particle& particle, bool forceTrigger = false);
    bool updateChaffBomb(ParticleHandle handle, Particle& particle, bool forceTrigger = false);
    bool updateChaff(ParticleHandle handle, Particle& particle);
    bool updateCluster(ParticleHandle handle, Particle& particle, bool forceTrigger = false);
    bool updateFlashbang(ParticleHandle handle, Particle& particle, bool forceTrigger = false);
    std::vector<ExplosiveFlash> explosiveFlashes_;
    bool hasActiveFireworks_ = false;
    bool stepParticleReactions(ParticleHandle handle, Particle& particle);
    bool applyReactionOutcome(ParticleHandle handle, Particle& particle,
                              const ReactionOutcome& out, const ReactionRule* sourceRule);
    void spreadReactionChain(ParticleHandle seedHandle, Material mat,
                             std::int16_t pendingRuleId, int delayMin, int delayMax, int maxDepth);
    void updateComets();
    struct SolidCluster {
        std::uint32_t id = 0;
        std::vector<ParticleHandle> members;
        int owner = -1;
        float motionX = 0.0f, motionY = 0.0f;
        float vx = 0.0f, vy = 0.0f;
        int quietTicks = 0;
        int toppleCooldown = 0;
        int lastShiftX = 0, lastShiftY = 0;
        int oscCount = 0;
        std::uint64_t sleepRevision = 0;
        bool asleep = false;
        bool needsSplit = false;
    };
    std::vector<SolidCluster> solidClusters_;
    std::uint32_t nextSolidGroup_ = 1;
    struct Membrane {
        std::uint32_t id = 0;
        Material material = Material::Soap;
        std::vector<ParticleHandle> shell;
        std::vector<ParticleHandle> cargo;
        float cx = 0.0f, cy = 0.0f;
        int radius = 7;
        float vx = 0.0f, vy = 0.0f;
        float carryX = 0.0f, carryY = 0.0f;
        float aspect = 1.0f;      // Squishy ellipse ratio (>1 stretched along squishAngle)
        float aspectVel = 0.0f;   // Harmonic spring velocity for jiggle
        float squishAngle = 0.0f; // Orientation of ellipse major axis (radians)
        float wanderAngle = 0.0f; // Smooth interplanetary meandering heading
        std::uint64_t originBody = 0; // Persistent GravityGrid::body ID where this bubble formed
        std::size_t initialShellCount = 0;
        std::size_t conservedShellMass = 0;
        int age = 0;
        bool ephemeral = false; // Bio-launched Pitcher-Pod bubbles mostly evaporate on pop (no soap flood!)
        std::uint8_t popKeepPct = 100; // % of shell pixels surviving pop (10% for thin-film abiotic bubbles)
    };
    std::vector<Membrane> membranes_;
    std::vector<ParticleHandle> membraneLiquidPool_;
    std::uint32_t nextMembraneId_ = 1;
    bool hasMembraneLiquid_ = false;
    void popMembrane(Membrane& m);
    bool tryShiftMembrane(Membrane& m, int dx, int dy);
    void reshapeMembrane(Membrane& m);
    void tryNucleateMembranes();
    bool launchBioBubble(int cx, int cy, float vx, float vy, std::uint64_t originBody,
                         const std::vector<Material>& cargoMats, float tempC);
    void updateMembranes();

    // Modular Life system (0.24.0+): organisms made of physical particles.
    struct Organism {
        std::uint32_t id = 0;
        SpeciesId species = SpeciesId::None;
        std::vector<ParticleHandle> body;
        std::vector<Cell> bodyOffsets; // Relative (x - root.x, y - root.y) to detect impact distortion
        std::vector<std::int8_t> waveOffsets; // Per-segment tangential sway offset for Kelp (-1, 0, +1)
        std::array<int, 4> reqTimers{};
        std::array<bool, 4> reqMet{};
        int hungerTimer = 0;
        bool hasFed = false;        // True once this organism has actually consumed food at least once (prevents zombie reproduction!)
        int excreteTimer = 0;
        int excreteCredits = 0;     // Queued O2 molecules to excrete (1:1 with consumed CO2)
        int sugarFuel = 0;          // Microbe sugar reserve (1 Soil -> 20 units; aerobic costs 1, anaerobic costs 6)
        int anaerobicCount = 0;     // Tracks anaerobic cycles so Yeast turns into 1-3 px Rot on death
        int moveStateTimer = 0;     // Reusable microbe rest/wiggle timer
        int moveStepCooldown = 0;
        bool moving = false;
        std::int8_t moveDir = 1;    // -1 or +1 tangential wiggle direction
        bool photosynth = false;    // Optional CO2 -> O2 leaf metabolism (Shift-click toggle on Grass/Tree/Moss)
        std::uint8_t growthFuel = 0; // Remaining growth pixels funded by last root substrate consumption (1 grain -> 3 px)
        int growTimer = 0;
        int reproTimer = 0;         // Countdown to next reproduction/seed-dispersal event
        int waveTimer = 0;          // Countdown to next gentle current-sway step (Kelp)
        int maxHeight = 4;
        int trunkHeight = 0;        // Current trunk/stem height (Trees & Mushrooms)
        bool trunkDone = false;     // True once trunk/stem finishes (or stops early at ceiling/atmo edge)
        std::uint8_t atmoOvershoot = 8; // Max px trunk/stem may extend past O2/CO2 atmosphere (4-11 px)
        std::uint8_t canopyStyle = 0; // Trees: 0=round,1=wide,2=pine,3=lean | Mushrooms: 1=mini,2=large,3=huge
        std::uint8_t colorVariant = 0; // Mushrooms: 0-2 cap color | Mold: 0-5 fun colony color
        std::int8_t leanDir = 1;      // -1 or +1 lateral lean direction
        bool mature = false;
        int age = 0;
        int maxAge = 0;             // Senescence lifespan (0 = immortal)
        bool alive = true;
        std::uint64_t originBody = 0; // Persistent GravityGrid::body ID where this organism originated
        std::uint8_t mutationChance = 0; // 0..50% from consuming mutagenic Glitter (starts at 0% for all organisms)
        float photonEnergyBank = 0.0f;   // Absorbed photon energy (IR+) for Plastivore plastic digestion
        // Balloon species (0.29.0) state: tethered buoyant oblong body + string + cargo + BTD multi-layer lives
        std::vector<ParticleHandle> balloonString;
        std::vector<Material> balloonCargo;
        bool balloonTethered = true;
        bool balloonBulbBuilt = false;
        int balloonBodyExpected = 0;
        float balloonVx = 0.0f, balloonVy = 0.0f;
        float balloonCarryX = 0.0f, balloonCarryY = 0.0f;
        float balloonWander = 0.0f;
        int balloonSwayOffset = 0, balloonBobOffset = 0;
        int balloonPopCooldown = 0;
        int grazedCooldown = 0;       // Cooldown after being nibbled by an herbivore so grazers spread out!
    };
    std::vector<Organism> organisms_;
    // O(1) spatial index for creditOrganismPhoton() (eliminates O(photons * organisms) scans in Radiation!)
    struct LightOrgCacheEntry { std::size_t orgIdx; int x, y; };
    std::vector<LightOrgCacheEntry> lightOrgCache_;
    std::vector<std::uint8_t> lightOrgChunkMask_;
    std::vector<std::uint32_t> lightOrgTouchedChunks_;
    int lightOrgCols_ = 0, lightOrgRows_ = 0;
    void rebuildLightOrgCache();

    struct Animal {
        std::uint32_t id = 0;
        SpeciesId species = SpeciesId::None;
        int owner = -1;               // Planetoid layer index (-1 = free space)
        float localX = 0.0f, localY = 0.0f; // Position in owner's local coordinates (feet center)
        float vx = 0.0f, vy = 0.0f;   // World velocity when airborne/jumping
        float ux = 0.0f, uy = -1.0f;  // Cached local surface "up" unit vector
        std::int8_t facing = 1;       // +1 or -1 along tangent
        std::uint8_t variant = 0;     // Coat color variant (0..2)
        std::uint8_t walkPhase = 0;   // Increments while walking for 4-frame animation
        bool adult = false;
        bool airborne = false;
        bool hasFed = false;
        bool alive = true;
        int age = 0, maxAge = 0;
        int growTimer = 0;
        int hungerTimer = 0;
        int reproTimer = 0;
        int breathTimer = 0;
        int excreteTimer = 0;
        int excreteCredits = 0;
        int grazeAnimTimer = 0;
        int jumpCooldown = 0;
        int wanderTimer = 0;
        int buriedTicks = 0;
        int hurtFlashTimer = 0;       // Flashes red when struck in combat
        int attackCooldown = 0;       // Cooldown between combat lunges
        int giveUpCooldown = 0;       // Predator cooldown after giving up a hunt
        int huntAttempts = 0;         // Number of lunges against current prey before giving up
        std::uint32_t combatTargetId = 0; // Active prey or attacker ID
        Material carriedSeed{};       // Bee pollinator virtual seed (drops as real pixel later!)
        int carriedSeedTimer = 0;
        bool frozen = false;          // Cryogenically frozen in open space (0.30.5: pauses metabolism & reqs)
        bool spaceFreezeRolled = false; // True once 50%/100% freeze roll occurred outside first gravity radius
        std::uint32_t tangledBalloonId = 0; // Balloon carrying this animal into space!
        std::uint8_t mothPhase = 0;   // SolarMoth: 0=SeekingSun, 1=ChargingAtSun, 2=ReturningToPlanet, 3=PlanetRoosting
        int mothPhaseTimer = 0;       // SolarMoth phase dwell / burst-charge timer
        bool scarabFedStoked = false; // Scarab: legacy flag synced with scarabFuelCharge >= 100
        int scarabFuelCharge = 0;     // Scarab: 0..100 stoked Starstuff breeding charge
        bool scarabSteering = false;  // Scarab: participating in colony star steering (wing-flutter animation!)
        bool scarabTired = false;     // Scarab: hunger hysteresis while pushing (pauses <35%, resumes >=78%)
        float scarabSteerDirX = 0.0f, scarabSteerDirY = 0.0f; // Active colony push direction (line up on trailing side!)
        std::uint64_t scarabTargetStar = 0; // Scarab: target star bodyId when jumping ship across space
        int scarabJumpCooldown = 0;
        float astrophageEnergy = 45.0f; // Astrophage: 0..100 solar light energy bank (propulsion + CO2 mitosis!)
        int astrophageThrustCooldown = 0; // Rate-limits red-photon exhaust emission
        int astrophageScanCooldown = 0;   // Rate-limits CO2 planet search
        std::uint64_t astrophageTargetBody = 0; // Target CO2 planet bodyId when migrating
        float temperature = 20.0f;
        AnimalState state = AnimalState::Roaming;
        std::array<int, 4> reqTimers{};
        std::array<bool, 4> reqMet{true, true, true, true};
        std::uint64_t originBody = 0;
    };
    std::vector<Animal> animals_;
    void updateAnimals();
    void updateScarabSteering();
    void updateAstrophagePhotons();
    bool isStarGravityGrid(const GravityGrid& g) const;
    void killAnimal(Animal& a, const char* cause = nullptr);
    bool nibbleOrganismPixel(std::uint32_t orgId, int wx, int wy);
    void animalWorldPos(const Animal& a, float& wx, float& wy) const;
    std::vector<Cell> animalFootprintCells(const Animal& a) const;
    std::array<bool, static_cast<std::size_t>(SpeciesId::Count)> speciesPhotosynth_{};
    std::unordered_map<std::uint64_t, std::vector<BodyLifeSample>> bodyLifeHistory_;
    struct SeedOriginInfo {
        std::uint64_t originBody = 0;
        std::uint64_t releaseTick = 0;
        std::uint64_t arrivedBody = 0;
        std::uint64_t arriveTick = 0;
        int evolutionEventIdx = -1;
    };
    std::unordered_map<ParticleHandle, SeedOriginInfo> seedOrigins_;
    std::vector<MigrationEvent> migrations_;
    std::vector<EvolutionEvent> evolutionEvents_;
    struct LastDeathInfo {
        std::uint64_t tick = 0;
        std::string cause;
    };
    std::unordered_map<std::uint64_t, LastDeathInfo> lastDeaths_; // key = (body << 8) | species
    struct BodyHistoryState {
        bool initialized = false;
        bool strangeletConsumed = false;
        int tempBucket = -1;
        int pendingTempBucket = -1;
        int pendingTempCount = 0;
        int oceanState = 0; // 0=dry, 1=liquid, 2=frozen
        Material dominantAtmo = Material{};
        int atmoCount = 0;
        std::uint64_t lastOrbitPrimary = 0;
        std::uint64_t lastEruptionTick = 0;
        std::uint64_t lastMassExtinctionTick = 0;
        std::array<bool, static_cast<std::size_t>(SpeciesId::Count)> speciesPresent{};
        std::array<int, static_cast<std::size_t>(SpeciesId::Count)> speciesZeroTicks{};
        std::vector<std::uint64_t> recentExtinctionTicks;
    };
    std::vector<HistoryEvent> history_;
    std::size_t historyGridCursor_ = 0;
    std::unordered_map<std::uint64_t, BodyHistoryState> bodyHistoryState_;
    std::unordered_map<std::uint64_t, std::string> bodyNameCache_;
    void updatePlanetaryHistory();
    int recordEvolutionEvent(EvolutionEventKind kind, int wx, int wy, SpeciesId fromSp, SpeciesId toSp, bool alreadyGerminated = false);
    bool tryConsumeNearbyGlitter(Organism& org, int radius = 7);
    void creditOrganismPhoton(int wx, int wy, float energy, bool reflected = false);
    void checkSeedArrivals();
    void recordBodyLifeHistory();
    std::uint32_t nextOrganismId_ = 1;
    Organism* findOrganism(std::uint32_t id);
    const Organism* findOrganism(std::uint32_t id) const;
    void killOrganism(Organism& org, bool stressDeath = false, const char* cause = nullptr);
    void waveKelpStep(Organism& org);
    void stepMicrobeMovement(Organism& org);
    void stepYeastMetabolism(Organism& org);
    void stepTerraformMicrobe(Organism& org);
    void stepRainbowFlowerMetabolism(Organism& org);
    void stepDecomposerMetabolism(Organism& org);
    void stepOrganismMetabolism(Organism& org, const SpeciesSpec& spec, bool allMet);
    void stepBalloon(Organism& org);
    void popBalloonLayer(Organism& org);
    bool tryShiftBalloon(Organism& org, int dx, int dy);
    void stepBurrower(Organism& org);
    void stepDeepVineHeatPipe(Organism& org);
    void stepCoreEater(Organism& org);
    void addLocalBioHeat(int cx, int cy, int radius, float deltaC, float minCap, float maxCap);
    bool reproduceOrganismStep(Organism& org, float flareAimX = 0.0f, float flareAimY = 0.0f, bool hasFlareAim = false);
    bool consumeRootSubstrate(const Organism& org);
    bool growOrganismStep(Organism& org, bool consumeSubstrate = true);
    void detachFromOrganism(ParticleHandle handle, Particle& particle);
    bool sproutFromSeed(ParticleHandle seedHandle, SpeciesId species);
    void updateLife();
    SolidCluster* findSolidCluster(std::uint32_t id);
    void updateSolids();
    void scheduleUnfused(ParticleHandle handle, const Particle& particle);
    void splitSolidCluster(std::size_t idx);
    bool tryShiftSolidCluster(SolidCluster& cluster, int dx, int dy, float meanDensity,
                              std::vector<std::uint8_t>* movedMask = nullptr);
    bool tryToppleSolidCluster(SolidCluster& cluster, int pivX, int pivY, int rotDir, float gx, float gy, float meanDensity);
    void fractureSolidOverhang(SolidCluster& cluster, float tx, float ty, float refX, float refY, float cutT, int heavySide);
    void orbitalKick();
    void advanceDebris(ParticleHandle h, Particle& p);
    struct DebrisStep { ParticleHandle handle; int dx,dy,projection; };
    std::vector<DebrisStep> debrisSteps_;
    void moveDebris();
    bool fieldChanged_ = false;
    bool addSource(Rail path);
    bool tryTranslation(int id, int dx, int dy);
    void translateContact(int id, int dx, int dy);
    bool advanceRails();
    void refreshOwners(bool awakeOnly = false);
    ParticlePool particles_;
    SimulationSettings settings_;
    std::mt19937 rng_;
    std::vector<ParticleHandle> scheduled_;
    struct ScheduledChunk {
        std::size_t begin = 0, end = 0;
        int owner = -1, lx = 0, ly = 0, wx = 0, wy = 0;
        bool pureGas = false;
        bool hasGas = false;
        bool settledPowder = false;
        std::int8_t gasParity = -1; // 0 or 1 for pre-interleaved pure-gas halves
    };
    std::vector<ScheduledChunk> scheduledChunks_;
    bool scheduleDirty_ = false;
    Vec2 previousCenter_{};
    SimulationSettings previousSettings_{};
    std::uint64_t tickCount_ = 0;
    std::uint64_t clearTick_ = 0;
    std::uint64_t lastSleepRebuild_ = 0;

    bool tryMove(ParticleHandle handle, Particle& particle, int dx, int dy);
    bool swapParticles(ParticleHandle first, ParticleHandle second);
    bool clayBraced(int x, int y, Vec2 gravity) const;
    bool powderCooling(const Particle& grain) const;
    bool tryDensitySort(ParticleHandle handle, Particle& particle, const FieldSample& gravity, const ChunkGrid* fastLayer, bool& hasOpenNeighbor, bool& canSleepBuried);
    bool tryPowderFallback(ParticleHandle handle, Particle& particle, const FieldSample& gravity, const ChunkGrid* fastLayer);
    enum class SearchMode { Surface, Sort, Displace };
    bool tryTangentialSearch(ParticleHandle handle, Particle& particle, SearchMode mode = SearchMode::Surface);
    void updateMaterial(ParticleHandle handle, Particle& particle);
    void updateGas(ParticleHandle handle, Particle& particle);
    void initGasState(Particle& particle);
    float gasCompressionRadius(const GravityGrid& g) const;
    bool canCompressGas(const Particle& p) const;
    bool shouldDecompressGas(const Particle& p) const;
};

} // namespace sim
