#include "core/resident.h"
#include "np_faces/now_playing_face.h"

// The stock engine's overlay layout requires an entry table even when
// the application never requests a theme scene.
ECHO_NP_FACES_ENTRY const NowPlayingFaces NOW_PLAYING_FACES = {
    .magic = NP_FACES_MAGIC,
    .draw = 0,
};
