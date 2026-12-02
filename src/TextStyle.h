#pragma once
#include "ofMain.h"

// TEXTO: ofDrawBitmapString solo trae caracteres ASCII, por eso no dibuja ñ, tildes ni ¿¡.
// El modelo sí los envía bien (UTF-8); el límite estaba en la fuente.
// Cargamos una fuente TrueType de bin/data (la obra usa noto-serif.ttf) con el alfabeto latino.
// Si falta el archivo, vuelve a la fuente bitmap y la obra sigue funcionando.
struct TextStyle {
	ofTrueTypeFont body, small, title;
	bool ready = false;
	void setup(const std::string & file = "noto-serif.ttf") {
		// Tamaños elegidos para acercarse a los de la fuente bitmap de respaldo (8 px por columna).
		ready = load(body, file, 13, 17.5f) && load(small, file, 11, 14.5f) && load(title, file, 34, 46.f);
		if (!ready) ofLogWarning("TextStyle") << "No se pudo cargar " << file << ": se usa la fuente bitmap (sin tildes ni ñ)";
	}
	// Mismo uso que ofDrawBitmapString(text,x,y).
	void draw(const std::string & text, float x, float y) const {
		if (ready)
			body.drawString(text, x, y);
		else
			ofDrawBitmapString(text, x, y);
	}
	// Texto chico (80%): etiquetas dentro de cuerpos. Se carga a ese tamaño en lugar de
	// escalar con ofScale(), que pixela la fuente. 6.4 px por columna.
	void drawSmall(const std::string & text, float x, float y) const {
		if (ready) {
			small.drawString(text, x, y);
			return;
		}
		ofPushMatrix();
		ofScale(.8f, .8f);
		ofSetDrawBitmapMode(OF_BITMAPMODE_MODEL);
		ofDrawBitmapString(text, x / .8f, y / .8f);
		ofPopMatrix();
	}
	// Título del afiche en el origen actual: 3.2 veces el texto común.
	void drawTitle(const std::string & text) const {
		if (ready) {
			title.drawString(text, 0, 0);
			return;
		}
		ofScale(3.2f, 3.2f);
		ofSetDrawBitmapMode(OF_BITMAPMODE_MODEL);
		ofDrawBitmapString(text, 0, 0);
	}

private:
	static bool load(ofTrueTypeFont & font, const std::string & file, int size, float lineHeight) {
		ofTrueTypeFontSettings settings(file, size);
		settings.addRanges({ ofUnicode::Latin1Supplement, ofUnicode::LatinA });
		settings.addRange(ofUnicode::GeneralPunctuation); // comillas “ ” y rayas —
		if (!font.load(settings)) return false;
		font.setLineHeight(lineHeight);
		return true;
	}
};