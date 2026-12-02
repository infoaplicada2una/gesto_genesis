#pragma once
#include "ofMain.h"
#include "ofxOsc.h"
#include <array>

// ENTRADA DEL CUERPO: recibe articulaciones por OSC (las manda python/pose_osc.py),
// decide qué pose es (clasificador geométrico) y solo la CONFIRMA si se sostiene
// holdSeconds. Así un gesto de paso no dispara eventos por error.

// Mismo orden que JOINTS en pose_osc.py
enum JointId { J_NOSE,
	J_LSH,
	J_RSH,
	J_LEL,
	J_REL,
	J_LWR,
	J_RWR,
	J_LHIP,
	J_RHIP,
	J_COUNT };

enum class PoseId { Absent,
	Neutral,
	ArmsSide,
	ArmsTorso,
	ArmsUp,
	WindLeft,
	WindRight };

inline const char * poseName(PoseId p) {
	switch (p) {
	case PoseId::Absent:
		return "Ausencia estelar";
	case PoseId::Neutral:
		return "Descanso divino";
	case PoseId::ArmsSide:
		return "Bendición acuática";
	case PoseId::ArmsTorso:
		return "Ira celestial";
	case PoseId::ArmsUp:
		return "Despertar solar";
	case PoseId::WindLeft:
		return "Aliento occidental";
	case PoseId::WindRight:
		return "Aliento oriental";
	}
	return "";
}

class PoseInput {
public:
	float holdSeconds = .8f; // cuánto hay que sostener una pose para confirmarla
	float torsoMargin = .15f; // cuánto se achica el rectángulo del torso (fracción de su ancho / alto) para no confundirlo con los brazos colgando
	float lostSeconds = 1.f; // sin articulaciones durante este tiempo = no hay cuerpo (Python ya espera 0.6 s antes)
	PoseId forced = PoseId::Absent; // teclas 1-6 fuerzan una pose para probar sin cámara; 0 la libera (Absent = sin forzar)

	void setup(int port) { receiver.setup(port); }

	void update(double now) {
		while (receiver.hasWaitingMessages()) {
			ofxOscMessage m;
			receiver.getNextMessage(m);
			lastAny = now; // cualquier mensaje (articulaciones o latido) prueba que Python sigue vivo
			if (m.getAddress() == "/pose/joints" && m.getNumArgs() >= J_COUNT * 3) {
				for (int i = 0; i < J_COUNT; ++i) {
					const glm::vec2 p(m.getArgAsFloat(i * 3), m.getArgAsFloat(i * 3 + 1));
					vis[i] = m.getArgAsFloat(i * 3 + 2);
					joint[i] = fresh ? p : glm::mix(joint[i], p, .55f); // suavizado contra el temblor
				}
				fresh = false;
				present_ = true;
				lastMsg = now;
				++rateCount;
			} // "/pose/present 0" es solo un latido: la pérdida del cuerpo se decide abajo, con tiempo de gracia
		}
		streamAlive_ = (now - lastAny) < 2.0;
		if (present_ && now - lastMsg > lostSeconds) {
			present_ = false;
			fresh = true;
		}
		if (now - rateSince >= 1.0) {
			rate_ = static_cast<float>(rateCount / (now - rateSince));
			rateCount = 0;
			rateSince = now;
		}
		const PoseId raw = classify();
		if (raw != candidate) {
			candidate = raw;
			since = now;
		}
		if (candidate != confirmed_ && now - since >= holdSeconds) confirmed_ = candidate;
		holdNow = (candidate != confirmed_) ? ofClamp(static_cast<float>((now - since) / holdSeconds), 0.f, 1.f) : 0.f;
	}

	bool present() const { return present_; }
	bool streamAlive() const { return streamAlive_; } // false = Python no manda nada
	PoseId confirmed() const { return confirmed_; }
	float rate() const { return rate_; } // mensajes OSC por segundo (diagnóstico: debería rondar 20-30)
	float holdProgress() const { return holdNow; } // 0..1 mientras se confirma una pose nueva

	// Articulaciones llevadas al rectángulo del cielo (en coordenadas virtuales).
	std::array<glm::vec2, J_COUNT> screenJoints(const ofRectangle & r) const {
		std::array<glm::vec2, J_COUNT> out;
		for (int i = 0; i < J_COUNT; ++i)
			out[i] = { r.x + joint[i].x * r.width, r.y + joint[i].y * r.height };
		return out;
	}

private:
	ofxOscReceiver receiver;
	std::array<glm::vec2, J_COUNT> joint {};
	std::array<float, J_COUNT> vis {};
	bool present_ = false, fresh = true, streamAlive_ = false;
	double lastMsg = 0, lastAny = -100, since = 0;
	PoseId candidate = PoseId::Absent, confirmed_ = PoseId::Absent;
	float holdNow = 0, rate_ = 0;
	int rateCount = 0;
	double rateSince = 0;

	// CLASIFICADOR: todo medido en "anchos de hombro" (sw), así no depende de qué tan
	// lejos esté la persona de la cámara. y crece hacia abajo, como en pantalla.
	PoseId classify() const {
		if (forced != PoseId::Absent) return forced;
		if (!present_) return PoseId::Absent;
		for (int i : { J_NOSE, J_LSH, J_RSH, J_LWR, J_RWR })
			if (vis[i] < .4f) return PoseId::Neutral;
		const glm::vec2 c = (joint[J_LSH] + joint[J_RSH]) * .5f;
		const float sw = std::max(.04f, glm::distance(joint[J_LSH], joint[J_RSH]));
		const glm::vec2 l = (joint[J_LWR] - c) / sw, r = (joint[J_RWR] - c) / sw; // muñecas relativas al pecho
		const bool lUp = joint[J_LWR].y < joint[J_NOSE].y, rUp = joint[J_RWR].y < joint[J_NOSE].y;
		if (lUp && rUp) return PoseId::ArmsUp;
		if (lUp && r.y > .2f) return PoseId::WindLeft;
		if (rUp && l.y > .2f) return PoseId::WindRight;
		if (l.x < -1.5f && r.x > 1.5f && std::fabs(l.y) < .7f && std::fabs(r.y) < .7f) return PoseId::ArmsSide;
		// Ambas muñecas dentro del rectángulo que forman hombros y caderas (un poco achicado: con los brazos
		// colgando al costado, las muñecas quedan justo en el borde y eso es la posición neutral).
		if (vis[J_LHIP] >= .4f && vis[J_RHIP] >= .4f) {
			const float x0 = std::min({ joint[J_LSH].x, joint[J_RSH].x, joint[J_LHIP].x, joint[J_RHIP].x });
			const float x1 = std::max({ joint[J_LSH].x, joint[J_RSH].x, joint[J_LHIP].x, joint[J_RHIP].x });
			const float y0 = std::min({ joint[J_LSH].y, joint[J_RSH].y, joint[J_LHIP].y, joint[J_RHIP].y });
			const float y1 = std::max({ joint[J_LSH].y, joint[J_RSH].y, joint[J_LHIP].y, joint[J_RHIP].y });
			const float mx = (x1 - x0) * torsoMargin, my = (y1 - y0) * torsoMargin;
			auto inTorso = [&](int j) { return joint[j].x > x0 + mx && joint[j].x < x1 - mx && joint[j].y > y0 + my && joint[j].y < y1 - my; };
			if (inTorso(J_LWR) && inTorso(J_RWR)) return PoseId::ArmsTorso;
		}
		return PoseId::Neutral;
	}
};