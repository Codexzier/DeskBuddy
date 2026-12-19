#include "music.h"
#include <Arduino.h>

namespace {
bool isPlaying = false;
}

namespace music {
void prev() { log_i("Musik: zurück (noch nicht umgesetzt)"); }
void togglePlay() {
  isPlaying = !isPlaying;
  log_i("Musik: %s (noch nicht umgesetzt)", isPlaying ? "Play" : "Pause");
}
void next() { log_i("Musik: vor (noch nicht umgesetzt)"); }
bool playing() { return isPlaying; }
}
