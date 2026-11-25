#pragma once
#include <stdint.h>
// GENERATED from a real trained sklearn DecisionTreeClassifier.
// Treat as CANDIDATE until tested on held-out trials and on the STM32.
// Feature order: ALS mean, motion mean delta mean, motion peak delta max,
// temperature C, relative humidity percent. FIVE 2-s snapshots each.
// Class IDs: 0=STUDY_READY, 1=IMPROVE_LIGHTING, 2=DESK_DISTURBANCE.
namespace studysense_ml {
static const bool kTrained = true;
static const char kModelDescription[] = "SKLEARN_TREE_CANDIDATE";
struct Node { int16_t feature; int16_t left; int16_t right; double threshold; uint8_t class_id; };
static const Node kNodes[11] = {
    {1, 1, 10, 189.29999542236328, 255u},
    {0, 2, 3, 34.000000953674316, 255u},
    {-1, -1, -1, 0.0, 1u},
    {3, 4, 7, 34.576000213623047, 255u},
    {2, 5, 6, 312.0, 255u},
    {-1, -1, -1, 0.0, 1u},
    {-1, -1, -1, 0.0, 0u},
    {2, 8, 9, 527.0, 255u},
    {-1, -1, -1, 0.0, 1u},
    {-1, -1, -1, 0.0, 2u},
    {-1, -1, -1, 0.0, 2u},
};
inline uint8_t Predict(const float features[5]) {
    int node = 0;
    for (unsigned depth = 0; depth < 11u; ++depth) {
        if (node < 0 || node >= static_cast<int>(sizeof(kNodes) / sizeof(kNodes[0]))) return 255u;
        const Node &current = kNodes[node];
        if (current.feature < 0) return current.class_id;
        const double value = static_cast<double>(features[current.feature]);
        node = (value <= current.threshold) ? current.left : current.right;
    }
    return 255u;
}
}
