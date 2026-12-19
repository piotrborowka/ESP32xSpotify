#ifndef SPOTIFYMANAGER_H
#define SPOTIFYMANAGER_H

#include <Arduino.h>

void setupSpotify();
void loopSpotify(); // Main polling loop

void playPause();
void nextTrack();
void prevTrack();
// Change the volume by a number of encoder detents. Returns false if the
// active device's volume is unknown or cannot be controlled.
bool adjustVolume(int steps);

#endif
