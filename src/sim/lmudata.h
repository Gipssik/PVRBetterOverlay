#pragma once

// Le Mans Ultimate's built-in shared memory interface ("LMU_Data"), mirrored from the game's
// Support\SharedMemoryInterface headers (via TinyPedal's MIT-licensed pyLMUSharedMemory mapping).
// Everything is packed to 4 bytes, like the game's headers. Sizes are checked against the Python mapping.
// Pure data: no Windows dependency, so the conversion is unit tested.

#include <cstddef>
#include <cstdint>

namespace pd::lmu {

inline constexpr const wchar_t* kSharedMemoryName = L"LMU_Data";
inline constexpr int kMaxVehicles = 104;
inline constexpr int kMaxPath = 260;

#pragma pack(push, 4)

struct Vec3 {
    double x, y, z;
};

struct Wheel {  // TelemWheelV01
    double suspensionDeflection, rideHeight, suspForce, brakeTemp, brakePressure, rotation;
    double lateralPatchVel, longitudinalPatchVel, lateralGroundVel, longitudinalGroundVel;
    double camber, lateralForce, longitudinalForce, tireLoad, gripFract;
    double pressure;        // kPa
    double temperature[3];  // Kelvin, left / center / right
    double wear;            // 1 = new
    char terrainName[16];
    uint8_t surfaceType;
    uint8_t flat, detached;
    uint8_t staticUndeflectedRadius;
    double verticalTireDeflection, wheelYLocation, toe;
    double tireCarcassTemperature;        // Kelvin
    double tireInnerLayerTemperature[3];  // Kelvin
    float optimalTemp;                    // Celsius
    uint8_t compoundIndex, compoundType;
    uint8_t expansion[18];
};

struct VehicleTelemetry {  // TelemInfoV01
    int32_t id;
    double deltaTime, elapsedTime;
    int32_t lapNumber;
    double lapStartET;
    char vehicleName[64];
    char trackName[64];
    Vec3 pos, localVel, localAccel;
    Vec3 ori[3];
    Vec3 localRot, localRotAccel;
    int32_t gear;
    double engineRPM, engineWaterTemp, engineOilTemp, clutchRPM;
    double unfilteredThrottle, unfilteredBrake, unfilteredSteering, unfilteredClutch;
    double filteredThrottle, filteredBrake, filteredSteering, filteredClutch;
    double steeringShaftTorque, front3rdDeflection, rear3rdDeflection;
    double frontWingHeight, frontRideHeight, rearRideHeight, drag, frontDownforce, rearDownforce;
    double fuel, engineMaxRPM;
    uint8_t scheduledStops, overheating, detached, headlights;
    uint8_t dentSeverity[8];
    double lastImpactET, lastImpactMagnitude;
    Vec3 lastImpactPos;
    double engineTorque;
    int32_t currentSector;
    uint8_t speedLimiter, maxGears, frontTireCompoundIndex, rearTireCompoundIndex;
    double fuelCapacity;
    uint8_t frontFlapActivated, rearFlapActivated, rearFlapLegalStatus, ignitionStarter;
    char frontTireCompoundName[18];
    char rearTireCompoundName[18];
    uint8_t speedLimiterAvailable, antiStallActivated;
    uint8_t unused[2];
    float visualSteeringWheelRange;
    double rearBrakeBias, turboBoostPressure;
    float physicsToGraphicsOffset[3];
    float physicalSteeringWheelRange;
    double deltaBest;
    double batteryChargeFraction;
    double electricBoostMotorTorque, electricBoostMotorRPM, electricBoostMotorTemperature, electricBoostWaterTemperature;
    uint8_t electricBoostMotorState;
    uint8_t lapInvalidated, absActive, tcActive, speedLimiterActive;
    uint8_t wiperState;
    uint8_t tc, tcMax, tcSlip, tcSlipMax, tcCut, tcCutMax, abs, absMax, motorMap, motorMapMax;
    uint8_t migration, migrationMax, frontAntiSway, frontAntiSwayMax, rearAntiSway, rearAntiSwayMax;
    uint8_t liftAndCoastProgress, trackLimitsSteps;
    float regen, stateOfCharge, virtualEnergy;
    float timeGapCarAhead, timeGapCarBehind, timeGapPlaceAhead, timeGapPlaceBehind;
    char vehicleModel[30];
    uint8_t vehicleClass, vehicleChampionship;
    uint8_t expansion[20];
    Wheel wheels[4];  // front left, front right, rear left, rear right
};

struct VehicleScoring {  // VehicleScoringInfoV01
    int32_t id;
    char driverName[32];
    char vehicleName[64];
    int16_t totalLaps;
    int8_t sector;        // 0 = sector 3, 1 = sector 1, 2 = sector 2
    int8_t finishStatus;  // 0 none, 1 finished, 2 dnf, 3 dq
    double lapDist, pathLateral, trackEdge;
    double bestSector1, bestSector2, bestLapTime;
    double lastSector1, lastSector2, lastLapTime;
    double curSector1, curSector2;
    int16_t numPitstops, numPenalties;
    uint8_t isPlayer;
    int8_t control;
    uint8_t inPits;
    uint8_t place;
    char vehicleClass[32];
    double timeBehindNext;
    int32_t lapsBehindNext;
    double timeBehindLeader;
    int32_t lapsBehindLeader;
    double lapStartET;
    Vec3 pos, localVel, localAccel;
    Vec3 ori[3];
    Vec3 localRot, localRotAccel;
    uint8_t headlights, pitState, serverScored, individualPhase;
    int32_t qualification;
    double timeIntoLap, estimatedLapTime;
    char pitGroup[24];
    uint8_t flag, underYellow, countLapFlag, inGarageStall;
    uint8_t upgradePack[16];
    float pitLapDist, bestLapSector1, bestLapSector2;
    uint64_t steamId;
    char vehFilename[32];
    int16_t attackMode;
    uint8_t fuelFraction;
    uint8_t drsState;
    uint8_t expansion[4];
};

struct ScoringInfo {  // ScoringInfoV01
    char trackName[64];
    int32_t session;  // 0 testday, 1-4 practice, 5-8 qualifying, 9 warmup, 10-13 race
    double currentET, endET;
    int32_t maxLaps;
    double lapDist;
    uint8_t resultsStreamPointer[8];
    int32_t numVehicles;
    uint8_t gamePhase;
    int8_t yellowFlagState;
    uint8_t sectorFlag[3];
    uint8_t startLight, numRedLights;
    uint8_t inRealtime;
    char playerName[32];
    char plrFileName[64];
    double darkCloud, raining, ambientTemp, trackTemp;
    Vec3 wind;
    double minPathWetness, maxPathWetness;
    uint8_t gameMode, isPasswordProtected;
    uint16_t serverPort;
    uint32_t serverPublicIP;
    int32_t maxPlayers;
    char serverName[32];
    float startET;
    double avgPathWetness;
    float sessionTimeRemaining;
    float timeOfDay;
    uint8_t isFixedSetup, trackGripLevel, cloudCoverage, trackLimitsStepsPerPenalty, trackLimitsStepsPerPoint;
    uint8_t expansion[187];
    uint8_t vehiclePointer[8];
};

struct ApplicationState {
    uint64_t appWindow;
    uint32_t width, height, refreshRate, windowed;
    uint8_t optionsLocation;  // 0 main UI, 1 track loading, 2 monitor, 3 on track
    char optionsPage[31];
    uint8_t expansion[204];
};

struct ScoringData {
    ScoringInfo scoringInfo;
    uint8_t scoringStreamSize[12];
    VehicleScoring vehScoringInfo[kMaxVehicles];
    char scoringStream[65536];
};

struct TelemetryData {
    uint8_t activeVehicles;
    uint8_t playerVehicleIdx;
    uint8_t playerHasVehicle;
    VehicleTelemetry telemInfo[kMaxVehicles];
};

struct PathData {
    char userData[kMaxPath], customVariables[kMaxPath], stewardResults[kMaxPath], playerProfile[kMaxPath],
        pluginsFolder[kMaxPath];
};

struct Events {
    uint32_t enter, exit, startup, shutdown, load, unload, startSession, endSession, enterRealtime, exitRealtime;
    uint32_t updateScoring, updateTelemetry, initApplication, uninitApplication, setEnvironment, ffb;
};

struct Generic {
    Events events;
    int32_t gameVersion;
    float ffbTorque;
    ApplicationState appInfo;
};

struct ObjectOut {
    Generic generic;
    PathData paths;
    ScoringData scoring;
    TelemetryData telemetry;
};

#pragma pack(pop)

static_assert(sizeof(Wheel) == 260);
static_assert(sizeof(VehicleTelemetry) == 1888);
static_assert(offsetof(VehicleTelemetry, wheels) == 848);
static_assert(offsetof(VehicleTelemetry, deltaBest) == 696);
static_assert(offsetof(VehicleTelemetry, virtualEnergy) == 776);
static_assert(sizeof(VehicleScoring) == 584);
static_assert(offsetof(VehicleScoring, vehicleClass) == 200);
static_assert(offsetof(VehicleScoring, steamId) == 536);
static_assert(sizeof(ScoringInfo) == 548);
static_assert(offsetof(ScoringInfo, sessionTimeRemaining) == 340);
static_assert(sizeof(Generic) == 332);
static_assert(sizeof(ScoringData) == 126832);
static_assert(sizeof(TelemetryData) == 196356);
static_assert(offsetof(ObjectOut, scoring) == 1632);
static_assert(offsetof(ObjectOut, telemetry) == 128464);
static_assert(sizeof(ObjectOut) == 324820);

}  // namespace pd::lmu
