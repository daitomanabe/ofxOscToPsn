#include "ofApp.h"

//--------------------------------------------------------------
void ofApp::setup() {
	ofSetFrameRate(60);
	ofSetVerticalSync(true);
	ofBackground(20);

	// Setup OSC sender
	// Target IP: localhost (127.0.0.1) or the IP where ofxOscToPsn is running
	// Target Port: 9000 (default listening port of ofxOscToPsn)
	sender.setup("127.0.0.1", 9000);
}

//--------------------------------------------------------------
void ofApp::update() {
	time = ofGetElapsedTimef();

	// Simulate 5 trackers moving in circles
	for (int i = 0; i < 5; i++) {
		float angle = time * (1.0f + i * 0.2f);
		float radius = 5.0f + i * 2.0f;

		float x = cos(angle) * radius;
		float y = sin(angle) * radius; // In OF, Y is down. PSN might want Y as height.
		float z = sin(time * 0.5f) * 2.0f; // bobbing up and down

		ofxOscMessage m;
		// Address pattern: /psn/<id> or /tracker/<id>
		m.setAddress("/psn/" + ofToString(i + 1));

		m.addFloatArg(x);
		m.addFloatArg(y);
		m.addFloatArg(z);

		// Optional: Orientation (Euler degrees)
		// m.addFloatArg(0); // rot x
		// m.addFloatArg(angle * RAD_TO_DEG); // rot y
		// m.addFloatArg(0); // rot z

		sender.sendMessage(m, false);
	}
}

//--------------------------------------------------------------
void ofApp::draw() {
	ofSetColor(255);
	ofDrawBitmapString("Sending OSC to 127.0.0.1:9000", 20, 30);
	ofDrawBitmapString("Simulating 5 trackers...", 20, 50);

	// Visualizing the trackers locally
	ofPushMatrix();
	ofTranslate(ofGetWidth() / 2, ofGetHeight() / 2);
	ofScale(20, 20); // Scale up for visibility

	for (int i = 0; i < 5; i++) {
		float angle = time * (1.0f + i * 0.2f);
		float radius = 5.0f + i * 2.0f;
		float x = cos(angle) * radius;
		float y = sin(angle) * radius;

		ofDrawCircle(x, y, 0.5);
		ofDrawBitmapString(ofToString(i + 1), x + 0.6, y);
	}
	ofPopMatrix();
}

//--------------------------------------------------------------
void ofApp::keyPressed(int key) {
}

//--------------------------------------------------------------
void ofApp::keyReleased(int key) {
}

//--------------------------------------------------------------
void ofApp::mouseMoved(int x, int y) {
}

//--------------------------------------------------------------
void ofApp::mouseDragged(int x, int y, int button) {
}

//--------------------------------------------------------------
void ofApp::mousePressed(int x, int y, int button) {
}

//--------------------------------------------------------------
void ofApp::mouseReleased(int x, int y, int button) {
}

//--------------------------------------------------------------
void ofApp::mouseEntered(int x, int y) {
}

//--------------------------------------------------------------
void ofApp::mouseExited(int x, int y) {
}

//--------------------------------------------------------------
void ofApp::windowResized(int w, int h) {
}

//--------------------------------------------------------------
void ofApp::gotMessage(ofMessage msg) {
}

//--------------------------------------------------------------
void ofApp::dragEvent(ofDragInfo dragInfo) {
}
