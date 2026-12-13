// What the thing in front of the camera looks like.
//
// This is the one question the descriptors cannot answer and the owner has
// had to answer by hand: a stick that says "keyboard" is only damning if the
// object in your hand looks like a flash drive. A camera can see the object,
// so the app can ask it instead of asking you.
//
// The model is small and it is yours: it knows nothing until you show it your
// own gear and say what it is. That is the honest way round - a classifier
// trained somewhere else on somebody else's pictures would be guessing at
// your desk, and would say so with the same confidence either way. Until it
// has been taught, it answers "cannot tell", and the app asks you as before.
#pragma once

#include "camera.h"
#include "verdict.h"

#include <array>
#include <string>
#include <vector>

namespace core::look {

constexpr int kFeatures = 16;
using Features = std::array<float, kFeatures>;

// Sixteen numbers describing a picture: colour, how much of the frame the
// object fills, its shape, and how busy its edges are. All 0..1, so none of
// them can drown out the others, and all are blind to the size of the frame.
Features features_of(const cam::Frame& f);

struct Guess {
    Looks what = Looks::NotSaid;
    int confidence = 0;       // 0..100: how far the nearest is ahead of the next
    bool sure = false;        // over the bar, and taught from enough pictures
    std::string why;          // said plainly on the screen
};

// How sure it has to be before the app acts on it rather than asking.
constexpr int kSureAt = 55;
constexpr int kNeedExamples = 2;   // of the winning kind, before it is ever sure

class Model {
public:
    void teach(Looks what, const Features& f);
    Guess guess(const Features& f) const;

    bool load(const std::string& path);
    bool save(const std::string& path) const;
    void forget();

    int taught(Looks what) const;
    int examples() const;
    bool empty() const { return kinds_.empty(); }
    std::vector<Looks> kinds() const;

private:
    struct Kind {
        Looks what = Looks::NotSaid;
        int count = 0;
        Features mean{};
    };
    std::vector<Kind> kinds_;
};

// The file it is kept in, under the user's own config folder. Empty when
// there is nowhere to put it.
std::string model_path();

} // namespace core::look
