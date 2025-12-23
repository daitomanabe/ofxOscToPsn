#include "ofApp.h"

void ofApp::setup() {
    ofSetWindowTitle("oscToPsnExample");
    ofSetFrameRate(60);

    settings.oscListenPort = 9000;
    settings.psnHost = "236.10.10.10";
    settings.psnPort = 56565;
    settings.sendAllKnownTrackers = true;
    settings.pruneAfterMillis = 2000;
    settings.versionHigh = 2;
    settings.versionLow = 2;
    settings.logOsc = false;

    sendAll = settings.sendAllKnownTrackers;
    bridge.setup(settings);
}

void ofApp::update() {
    // This reads OSC and (by default) sends PSN immediately on each message.
    bridge.update();
}

void ofApp::draw() {
    ofBackground(18);

    bridge.drawDebug(12, 12, 640, 260);

    ofSetColor(255);
    const std::string help =
        "Send OSC:\n"
        "  /psn/<id> x y z [ori_x ori_y ori_z]\n"
        "Example:\n"
        "  /psn/1 0.0 1.2 3.4\n\n"
        "Keys:\n"
        "  SPACE: toggle send-all vs last-only\n"
        "  s: send a packet now (manual)\n";

    ofDrawBitmapString(help, 12, 310);
}

void ofApp::keyPressed(int key) {
    if (key == ' ') {
        sendAll = !sendAll;
        settings.sendAllKnownTrackers = sendAll;
        // The bridge stores settings internally; simplest is re-setup.
        bridge.setup(settings);
        ofLogNotice() << "sendAllKnownTrackers = " << (sendAll ? "true" : "false");
    }
    if (key == 's') {
        bridge.sendNow(sendAll);
    }
}
