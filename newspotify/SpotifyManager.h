#ifndef SPOTIFYMANAGER_H
#define SPOTIFYMANAGER_H

#include <Arduino.h>

void setupSpotify();
void loopSpotify(); // Main polling loop

void playPause();
void nextTrack();
void prevTrack();

#endif
