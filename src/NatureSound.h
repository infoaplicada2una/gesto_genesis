#pragma once
#include "NatureEvents.h"
#include "ofMain.h"
#include <vector>

// SONIDO DEL CLIMA. Los archivos van en bin/data/: lluvia.mp3, viento.mp3, trueno1.mp3 y trueno2.mp3
//   lluvia y viento: loop mientras el evento esté visible. El volumen sigue la intensidad del evento
//                    (NatureEvents::level), que ya sube con "attack" y baja con "release": ese es el fade in / fade out.
//   viento:          paneo según la dirección de la que viene (viene de la derecha -> más fuerte a la derecha).
//   trueno:          cada rayo elige al azar trueno1 o trueno2 y lo hace sonar entre thunderMin y thunderMax segundos después de que aparece.
// Si falta un archivo, se avisa en el log y la obra sigue sin ese sonido.
struct NatureSound {
	// ---- Ajustes
	float rainVol = .8f, windVol = .8f, thunderVol = 1.f; // volumen máximo de cada sonido (0..1)
	float windPan = .5f;                                  // cuánto se corre el viento hacia un lado (0 = sin paneo, 1 = todo a un lado)
	float panSmooth = 2.5f;                               // qué tan rápido gira el paneo cuando cambia la dirección (más = más rápido)
	float thunderMin = .1f, thunderMax = .8f;             // demora del trueno tras el rayo (s)

	void setup() {
		rainOk = load(rain, "lluvia.mp3", true, false);
		windOk = load(wind, "viento.mp3", true, false);
		const char * files[kThunders] = { "trueno1.mp3", "trueno2.mp3" };
		for (int i = 0; i < kThunders; ++i)
			thunderOk[i] = load(thunder[i], files[i], false, true); // multiplay: varios truenos pueden superponerse
	}

	// Llamar una vez por cuadro. strikes: contador de rayos de Ecosystem (crece con cada rayo que se dibuja).
	void update(double now, float dt, const NatureEvents & ev, int strikes) {
		loop(rain, rainOk, ev(Ev::Rain), rainVol);

		// viento: dirección "de la que viene" = opuesta a hacia dónde sopla. windDir>0 sopla hacia la derecha -> viene de la izquierda.
		const float wl = ev(Ev::Wind);
		const float target = ofClamp(-ev.windDir * windPan, -1.f, 1.f);
		if (!windWasOn) pan = target; // al empezar el viento arranca ya del lado correcto
		else pan += (target - pan) * ofClamp(panSmooth * dt, 0.f, 1.f);
		windWasOn = wl > .001f;
		loop(wind, windOk, wl, windVol);
		if (windOk && windWasOn) wind.setPan(pan);

		// trueno: cada rayo nuevo agenda su sonido con una demora al azar
		if (strikes < lastStrikes) lastStrikes = strikes;
		for (; lastStrikes < strikes; ++lastStrikes) {
			const int which = pickThunder();
			if (which >= 0) pending.push_back({ now + ofRandom(thunderMin, thunderMax), which });
		}
		for (size_t i = 0; i < pending.size();) {
			if (now >= pending[i].at) {
				thunder[pending[i].which].setVolume(thunderVol);
				thunder[pending[i].which].play();
				pending.erase(pending.begin() + i);
			} else
				++i;
		}
	}

	// Al reiniciar la obra (R): silencio y sin truenos pendientes.
	void reset() {
		pending.clear();
		stopAll();
	}

	void stopAll() {
		if (rainOk && rain.isPlaying()) rain.stop();
		if (windOk && wind.isPlaying()) wind.stop();
		windWasOn = false;
	}

private:
	static constexpr int kThunders = 2;
	struct Pending {
		double at; // instante (ofGetElapsedTimef) en que suena
		int which; // cuál de los truenos (0 = trueno1, 1 = trueno2)
	};
	ofSoundPlayer rain, wind, thunder[kThunders];
	bool rainOk = false, windOk = false, windWasOn = false;
	bool thunderOk[kThunders] = { false, false };
	float pan = 0.f;
	int lastStrikes = 0;
	std::vector<Pending> pending; // truenos agendados

	// Elige al azar uno de los truenos cargados (si uno falta, usa el otro). -1 si no hay ninguno.
	int pickThunder() const {
		int ok[kThunders], n = 0;
		for (int i = 0; i < kThunders; ++i)
			if (thunderOk[i]) ok[n++] = i;
		return n == 0 ? -1 : ok[static_cast<int>(ofRandom(static_cast<float>(n)))];
	}

	static bool load(ofSoundPlayer & p, const std::string & file, bool looped, bool multi) {
		if (!ofFile::doesFileExist(ofToDataPath(file))) {
			ofLogWarning("sound") << "Falta bin/data/" << file << ": se sigue sin ese sonido";
			return false;
		}
		if (!p.load(file, false)) { // false: se carga entera en memoria (mejor para loops y para disparos puntuales)
			ofLogError("sound") << "No se pudo cargar " << file;
			return false;
		}
		p.setLoop(looped);
		p.setMultiPlay(multi);
		return true;
	}

	// Loop con volumen = intensidad del evento: suena mientras level > 0 (incluye el fade in y el fade out).
	static void loop(ofSoundPlayer & p, bool ok, float level, float maxVol) {
		if (!ok) return;
		if (level > .001f) {
			if (!p.isPlaying()) {
				p.setVolume(0.f); // sin pico al arrancar: el volumen sube con el nivel
				p.play();
			}
			p.setVolume(level * maxVol);
		} else if (p.isPlaying())
			p.stop();
	}
};
