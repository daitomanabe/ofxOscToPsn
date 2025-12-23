#pragma once

#include "ofMain.h"
#include "ofxOscToPsn.h"

class ofApp : public ofBaseApp {
public:
    void setup() override;
    void update() override;
    void draw() override;

    void keyPressed(int key) override;

private:
    ofxOscToPsn bridge;
    ofxOscToPsn::Settings settings;

    bool sendAll = true;
};
