#pragma once
#include "Ecosystem.h"
#include "NatureEvents.h"
#include "NatureSound.h"
#include "NatureSpec.h"
#include "PoseInput.h"
#include "TextStyle.h"
#include "ofMain.h"
#include "ofxLocalAI.h"

// Recorrido: pose_osc.py -> PoseInput (confirma la pose) -> NatureEvents (duración mínima)
//            -> Ecosystem (Box2D + clima + vida) -> draw.
// El LLM (Ollama) corre aparte, sin bloquear: narra las consecuencias de las acciones del dios y puede conceder semillas.
//   CONEXIÓN  ofxLocalAI   HTTP con Ollama
//   CONTRATO  NatureSpec   qué respuesta del modelo aceptamos
//   OBRA      Ecosystem    cómo se ve y se comporta el mundo
class ofApp : public ofBaseApp {
public:
	void setup() override;
	void update() override;
	void draw() override;
	void keyPressed(int key) override;
	void exit() override;
	void response(ofJson & event);
	void error(std::string & message);

private:
	int monitorDestino = 0, esperaMonitor = 0; // monitor elegido con M; cuadros de espera antes del fullscreen
	void connect();
	void maybeAsk(double now);
	void ask(double now);
	std::string describeState() const;
	void drawMessage() const;
	void drawHud() const;
	void drawBars() const; // barras de flora y fauna
	void drawWin() const; // pantalla de juego ganado

	ofxLocalAI llm;
	TextStyle text;
	PoseInput pose;
	NatureEvents events;
	Ecosystem world;
	NatureSound sound;
	NatureSpec nature;

	std::string modelId, url, systemPrompt, status = "Iniciando...", detail, message, lastAlert;
	mutable std::string wrapped;
	mutable float wrappedW = -1.f; // mensaje ya cortado en líneas (se recalcula solo si cambia el mensaje o el ancho)
	bool initialized = false, pending = false, showHud = true, debug = false, alertEdge = false, eventEdge = false;
	double lastAsk = -100, messageAt = -100, wonAt = -1; // wonAt: cuándo se ganó (-1 = todavía no)
	float askEvery = 25.f;
	int threads = 0, rejected = 0; // hilos de Ollama (0 = automático); respuestas rechazadas seguidas
	PoseId lastPose = PoseId::Absent;
	std::array<float, 4> usage {}; // segundos acumulados de cada evento: el "temperamento" del dios
	const ofRectangle skyRect { 250.f, 20.f, 780.f, 440.f }; // dónde se dibuja la silueta (espacio virtual)
	float prevMoist = 0, prevHeat = .3f;
	int prevPlants = 0, prevCreatures = 0; // estado al último mensaje: para narrar los cambios

	void drawHint() const; // pista cuando el dios lleva mucho tiempo quieto
	std::string pickHint() const;
	float hintAfter = 10.f; // segundos en pose neutral antes de mostrar la pista
	double neutralSince = -1; // desde cuándo está confirmada la pose neutral (-1 = no lo está)
	float hintAlpha = 0; // fundido de entrada/salida (0..1)
	std::string hint;

	void drawBanner(const std::string & label, const std::string & body, const ofColor & col, float alpha) const;
	void drawNotice() const; // aviso de catástrofe
	bool triggerCatastrophe(const std::string & kind);
	std::string allowedCat, notice; // catástrofes ofrecidas al LLM en la última consulta / aviso en pantalla
	double lastCatastrophe = -100, noticeAt = -100;
	float catCooldown = 20.f, catChance = 1.f; // segundos mínimos entre catástrofes / probabilidad de ofrecer una en cada consulta

	bool messageRed = false; // el mensaje actual narra una catástrofe de la naturaleza: se dibuja en rojo

	bool quickRetry = false; // la última respuesta se rechazó por no cumplir la catástrofe pedida

	bool warming = false;
	void warmUp();
};
