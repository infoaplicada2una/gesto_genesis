#include "ofApp.h"
// Punto de entrada. 1280x720 (16:9) para proyectar; F alterna pantalla completa.
int main() {
    ofSetupOpenGL(1280,720,OF_WINDOW);
    return ofRunApp(std::make_shared<ofApp>());
}
