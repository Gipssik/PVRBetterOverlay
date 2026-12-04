#include <cstdio>

#include "pimaxconfig.h"

using namespace pd::pimax;

static int g_failures = 0;

#define CHECK(cond)                                                    \
    do {                                                               \
        if (!(cond)) {                                                 \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++g_failures;                                              \
        }                                                              \
    } while (0)

static void testScopes() {
    CHECK(scopeFor(kBrightness, ValueKind::Real) == Scope::Int);
    CHECK(scopeFor(kLocalDimming, ValueKind::Integer) == Scope::Float);
    CHECK(scopeFor(kRenderLevel, ValueKind::Integer) == Scope::GlobalAppInt);
    CHECK(scopeFor(kRenderRate, ValueKind::Integer) == Scope::GlobalAppFloat);
    CHECK(scopeFor(kQuadViewsOn, ValueKind::Integer) == Scope::GlobalAppInt);
    CHECK(scopeFor(kCenterLevel, ValueKind::Integer) == Scope::GlobalAppInt);
    CHECK(scopeFor("runtime_color_brightness_0_rgb", ValueKind::Real) == Scope::GlobalAppVector3);
    CHECK(scopeFor("display_timing_name", ValueKind::Integer) == Scope::String);
    // Unknown keys: inferred from the value.
    CHECK(scopeFor("piplay_fov_level_count", ValueKind::Integer) == Scope::Int);
    CHECK(scopeFor("something_new", ValueKind::Real) == Scope::Float);
    CHECK(scopeFor("something_new", ValueKind::String) == Scope::String);
    CHECK(scopeFor("something_new", ValueKind::Vector3) == Scope::GlobalAppVector3);
}

static void testApplyRules() {
    CHECK(isProfileKey(kBrightness));
    CHECK(isProfileKey(kQuadViewsLevel));
    CHECK(isProfileKey("piplay_fov_level_count"));  // EVO's FOV preset item
    CHECK(!isProfileKey("piplay_quadviews_quick_gaze_resolution_scale"));
    CHECK(!isProfileKey("piplay_support_quadviews"));
    CHECK(!isProfileKey("runtime_recline_mode"));
    CHECK(isSkippedOnApply("display_timing_name"));
    CHECK(isSkippedOnApply("runtime_display_timing_selection"));
    CHECK(isSkippedOnApply("runtime_recline_mode"));
    CHECK(!isSkippedOnApply(kBrightness));
    CHECK(isHeadsetSpecific(kFovLevel));
    CHECK(isHeadsetSpecific("runtime_fov_custom_left_outer_percent"));
    CHECK(isHeadsetSpecific("runtime_display_timing_selection"));
    CHECK(!isHeadsetSpecific(kRenderRate));
    CHECK(applyOrder(kBrightness) < applyOrder("display_timing_name"));
    CHECK(applyOrder("display_timing_name") < applyOrder("runtime_display_timing_selection"));
}

static void testOptions() {
    CHECK(quadViewsOptions().size() == 5 && quadViewsOptions().front().value == -1);
    CHECK(centerRenderingOptions().size() == 4 && centerRenderingOptions().back().value == 2);
    CHECK(renderPresetRate(0) == 0.5f && renderPresetRate(1) == 0.75f && renderPresetRate(2) == 1.0f);
    CHECK(renderPresetRate(-1) == 0.0f && renderPresetRate(kRenderCustom) == 0.0f);
}

static void testNames() {
    const std::vector<std::wstring> titles{L"Default", L"Le Mans Ultimate", L"iRacing"};
    CHECK(validateProfileName(L"", titles) == NameError::Required);
    CHECK(validateProfileName(L"   ", titles) == NameError::Required);
    CHECK(validateProfileName(L"iracing", titles) == NameError::Exists);
    CHECK(validateProfileName(L"  Le Mans Ultimate ", titles) == NameError::Exists);
    CHECK(validateProfileName(L"Assetto Corsa", titles) == NameError::None);
    std::vector<std::wstring> many(kMaxProfiles, L"x");
    for (size_t i = 0; i < many.size(); ++i) many[i] += std::to_wstring(i);
    CHECK(validateProfileName(L"New", many) == NameError::Limit);
    CHECK(trimName(L"  a b \t") == L"a b");
    CHECK(displayTitle("default", L"${DEFAULT_PROFILE_TITLE}") == L"Default");
    CHECK(displayTitle("default", L"") == L"Default");
    CHECK(displayTitle("8b34b4", L"Le Mans Ultimate") == L"Le Mans Ultimate");
    CHECK(displayTitle("x", L"") == L"Untitled");
    CHECK(sameNumber(0.85, 0.8500000238418579));
    CHECK(!sameNumber(0.85, 0.9));
    CHECK(*nameErrorText(NameError::Exists) != L'\0');
}

int main() {
    testScopes();
    testApplyRules();
    testOptions();
    testNames();
    if (g_failures) {
        std::printf("%d failure(s)\n", g_failures);
        return 1;
    }
    std::printf("pimaxconfig_test: all passed\n");
    return 0;
}
