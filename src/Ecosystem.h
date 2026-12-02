#pragma once
#include "NatureEvents.h"
#include "ofMain.h"
#include "ofxBox2d.h"
#include <array>
#include <memory>
#include <vector>

// ECOSISTEMA: el paisaje y sus reglas. Todo se calcula en un espacio virtual de 1280x720
// que ofApp escala a la ventana (así la proyección puede tener cualquier resolución).
//
// Box2D se usa para lo que es físico de verdad:
//   - el terreno (cadena estática), las gotas de lluvia, las semillas y los animales levantados por el tornado (círculos dinámicos)
// La silueta del dios es solo visual: NO colisiona con la lluvia ni con nada.
// El resto (humedad por sector, calor, inundación, fuego, plantas, fauna) es un modelo simple
// que se actualiza 10 veces por segundo. Los números a ajustar están en Tuning.
constexpr float VW = 1280.f, VH = 720.f;
constexpr int COLS = 80; // sectores del terreno

struct Tuning { // afinación de parámetros
	float dropsPerSec = 70.f, dropMoisture = .06f, maxDrops = 320.f;
	// Calor: tiende a baseHeat con constante de tiempo ~1/coolRate (33 s). Con sol pleno el equilibrio es baseHeat + sunHeat/coolRate (~.7);
	// con lluvia plena baja a baseHeat - rainCool/coolRate (~.1). Sube y baja de a poco, sin saltos.
	float sunHeat = .012f, coolRate = .03f, baseHeat = .30f, rainCool = .006f;
	// Humedad: se evapora lento; la vegetación retiene (evapGreenShield: fracción de evaporación que frena una tierra totalmente verde)
	float evapBase = .0012f, evapHeat = .02f, evapWind = .006f, runoff = .03f, evapGreenShield = .5f;
	float overflowToFlood = .03f, floodDrain = .012f, floodEvap = .03f;
	float windAccel = 18.f, boltsPerSec = .6f, plantGrow = .06f, lifeSpeed = 2.5f; // lifeSpeed: 1 = ritmo original; más alto = la vida va más rápido
	int maxPlants = 80, maxCreatures = 70;
	float breedEnergy = .65f, breedCost = .3f, breedMin = 8.f, breedMax = 13.f; // reproducción: energía mínima, energía que gasta, y segundos entre crías (se dividen por lifeSpeed)
	float homeSpread = 150.f; // la cría nace con su territorio a esta distancia (px) del de la madre: así no arranca lejos de la comida
	float hungerOn = .6f, hungerOff = .95f; // un animal empieza a buscar comida con energía < hungerOn y deja de comer al llegar a hungerOff
	float plantSpacing = 7.f; // distancia mínima entre plantas (px). maxPlants * plantSpacing debe ser menor que el ancho (1280)
	// META: cada barra llega al 100% con el máximo de plantas vivas (maxPlants) o de animales (maxCreatures)
	float barSpeed = .2f; // barSpeed: lo que sube o baja una barra por segundo (1 = 100%)
	// SEMILLAS: pocas, caen rápido y el viento apenas las desvía
	int maxSeeds = 18, grantMax = 2; // máximo en el aire a la vez / máximo que concede el LLM por respuesta
	float seedMin = 10.f, seedMax = 20.f; // segundos entre semillas de una misma planta (se dividen por lifeSpeed)
	float seedAdult = .7f; // crecimiento (0..1) a partir del cual una planta ya suelta semillas
	float seedFall = 10.5f, seedWind = .25f, seedLife = 12.f; // seedFall: gravedad que se le quita (menos = cae más rápido); seedWind: parte del viento que sienten
	// TORNADO
	float tornadoSeconds = 5.f, tornadoSpeed = 220.f, tornadoCapture = 55.f, tornadoHeight = 320.f; // duración (s), velocidad horizontal máxima (px/s), radio de captura en la base (px), alto del cono (px)
	float flierOmega = 6.f; // velocidad angular de las vueltas (rad/s)
	int maxFliers = 24;
};

struct Cell {
	float moisture = 0.f, fertility = .25f, burn = 0.f, seedBank = 0.f, greenness = 0.f; // greenness: qué tan verde está la tierra (0..1)
};
struct Plant {
	float x = 0, growth = .02f, health = 1.f, phase = 0, deadT = 0, seedTimer = 6.f;
	int kind = 0;
	bool dead = false;
};
struct Creature {
	float x = 0, dir = 1.f, energy = .7f, age = 0, repro = 8.f, phase = 0, turnT = 0, home = 0; // home: centro de su territorio
	float hue = 0; // color propio (0..255): no depende del ambiente
	int species = 0;
	bool hungry = false; // solo come mientras tiene hambre (histéresis entre hungerOn y hungerOff)
};
struct Drop {
	std::shared_ptr<ofxBox2dCircle> c;
	float age = 0;
};
struct Seed {
	std::shared_ptr<ofxBox2dCircle> c;
	float age = 0;
};
struct Bolt {
	std::vector<glm::vec2> pts;
	float age = 0;
};
struct Splash {
	glm::vec2 p;
	float age = 0;
};
struct Gust {
	float x, y, dir, speed, len;
}; // racha de viento (solo visual)
struct Flier { // animal levantado por el tornado: es un cuerpo de Box2D
	std::shared_ptr<ofxBox2dCircle> c;
	Creature who;
	float age = 0, hold = 3.f, relAge = 0, h = 0, hMax = 200.f, rise = 120.f, rf = .8f, theta = 0, omega = 6.f, z = 1.f, ang = 0.f, spinRate = 8.f;
	// h: altura sobre la base del cono. theta: ángulo de su órbita. z = sin(theta): profundidad (>0 = delante del cono, <0 = detrás)
	bool released = false;
};
struct Tornado {
	bool on = false;
	float x = 0, vx = 0, dir = 1.f, t = 0, T = 5.f, str = 0.f, seed = 0.f;
};
struct Puff {
	glm::vec2 pos;
	float age = 0;
};
class Ecosystem {
public:
	Tuning tune;
	// Estado legible desde afuera (HUD y prompt del LLM)
	float heat = .3f, flood = 0.f, avgMoist = 0.f, biomass = 0.f, flora = 0.f, fauna = 0.f, life = 0.f; // flora y fauna: barras 0..1; life: su promedio
	int plantsAlive = 0, creaturesAlive = 0, births = 0, fires = 0;
	std::string alert; // "", "sequia", "inundacion", "incendio", "tornado"
	bool won = false; // flora y fauna al 100%: juego ganado
	int strikes = 0; // rayos caídos desde que arrancó el programa (nunca se reinicia): ofApp lo usa para disparar el trueno

	// Altura del terreno. La fórmula se evalúa una sola vez por píxel y después se interpola: se llama cientos de veces por cuadro.
	static float terrainY(float x) {
		static const std::array<float, int(VW) + 2> lut = [] {
			std::array<float, int(VW) + 2> t {};
			for (int i = 0; i < int(t.size()); ++i) {
				const float px = static_cast<float>(i);
				const float basin = 60.f * std::exp(-std::pow((px - 640.f) / 230.f, 2.f)); // valle central: se inunda primero
				t[i] = 540.f - 70.f * ofNoise(px * .0035f, 1.3f) - 24.f * ofNoise(px * .02f, 5.5f) + basin;
			}
			return t;
		}();
		x = ofClamp(x, 0.f, VW);
		const int i = static_cast<int>(x);
		return lut[i] + (lut[i + 1] - lut[i]) * (x - i);
	}

	void setup() {
		box2d.init();
		box2d.setGravity(0, 14);
		box2d.setFPS(60.f);
		box2d.setIterations(8, 3);
		for (int i = 0; i < COLS; ++i)
			cellY[i] = terrainY((i + .5f) * VW / COLS);
		for (int i = 0; i <= 128; ++i)
			ground.addVertex(i * VW / 128.f, terrainY(i * VW / 128.f));
		ground.setPhysics(0.f, .2f, .6f);
		ground.create(box2d.getWorld());
		mountain[0] = buildMountain(380.f, 95.f, 10.f); // las montañas no cambian: solo su color
		mountain[1] = buildMountain(455.f, 95.f, 30.f);

		initState();
	}

	void reset() {
		initState();
	}

	// La silueta (coordenadas virtuales) solo se dibuja; las manos orientan dónde caen los rayos.
	void setBody(const std::array<glm::vec2, J_COUNT> & pts, bool present) {
		sil = pts;
		silPresent = present;
	}

	void update(float dt, double now, const NatureEvents & ev) {
		clock = now;
		rainL = ev(Ev::Rain);
		sunL = ev(Ev::Sun);
		boltL = ev(Ev::Bolt);
		windL = ev(Ev::Wind);
		windDir = ev.windDir;
		rainAcc += rainL * tune.dropsPerSec * dt;
		while (rainAcc >= 1.f) {
			rainAcc -= 1.f;
			if (drops.size() < static_cast<size_t>(tune.maxDrops)) spawnDrop();
		}
		boltAcc += boltL * tune.boltsPerSec * dt;
		if (boltAcc >= 1.f) {
			boltAcc -= 1.f;
			strike();
		}
		if (boltsLeft > 0) { // tormenta de rayos de la naturaleza
			boltTimer -= dt;
			if (boltTimer <= 0.f) {
				strike(false);
				--boltsLeft;
				boltTimer = ofRandom(.35f, 1.1f);
			}
		}
		const float accel = windDir * windL * tune.windAccel; // el viento empuja gotas y semillas
		if (windL > .01f)
			for (auto & d : drops)
				push(d.c, accel, dt);
		driftSeeds(accel, dt); // las semillas son livianas: caen despacio y el viento las arrastra
		updateGusts(dt);
		updateTornado(dt);
		updateFliers(dt); // antes de box2d.update(): acá se les da la aceleración a los cuerpos
		box2d.update();
		processDrops(dt);
		processSeeds(dt);
		flash = std::max(0.f, flash - 3.f * dt);
		for (auto & b : bolts)
			b.age += dt;
		bolts.erase(std::remove_if(bolts.begin(), bolts.end(), [](const Bolt & b) { return b.age > .45f; }), bolts.end());
		for (auto & s : splashes)
			s.age += dt;
		splashes.erase(std::remove_if(splashes.begin(), splashes.end(), [](const Splash & s) {
			return s.age > .4f;
		}),
			splashes.end());
		stepAcc += dt;
		if (stepAcc >= .1f) {
			stepLife(stepAcc);
			stepAcc = 0.f;
		}
	}

	// ¿Las condiciones son buenas como para que la naturaleza "regale" semillas?
	bool favorable() const {
		return avgMoist > .2f && avgMoist < .75f && heat > .2f && heat < .75f && flood < .1f;
	}
	void grantSeeds(int n) {
		for (int i = 0; i < std::min(n, tune.grantMax); ++i)
			spawnSeed(ofRandom(100.f, VW - 100.f), -10.f, ofRandom(-1.f, 1.f), 1.f);
	}
	// ------------------------------------------------------------------ catástrofes (las decide el LLM; las ejecuta el código)
	bool canFire() const { return !fireCandidates().empty(); }
	bool canTornado() const { return !tornado.on && fliers.empty() && creaturesAlive >= 3; }
	bool tornadoBusy() const { return tornado.on || !fliers.empty(); }

	bool triggerFlood() {
		if (flood > .5f) return false;
		flood = std::max(flood, .4f); // el agua sube ya; ofApp suma además lluvia natural
		return true;
	}
	bool triggerFire() {
		const auto cand = fireCandidates();
		if (cand.empty()) return false;
		const int c = cand[static_cast<size_t>(ofRandom(static_cast<float>(cand.size())))];
		for (int k = -1; k <= 1; ++k) {
			const int i = c + k;
			if (i < 0 || i >= COLS || cellY[i] > waterY()) continue;
			cells[i].burn = 1.f;
			cells[i].moisture = std::min(cells[i].moisture, .2f); // seco: el fuego se propaga solo
		}
		return true;
	}
	bool triggerBolts(int n) { // rayos de la naturaleza: no buscan las manos del dios
		boltsLeft += n;
		boltTimer = 0.f;
		return true;
	}

	float tornadoDir() const { return tornado.vx >= 0.f ? 1.f : -1.f; }
	float tornadoStrength() const { return tornadoL; }
	bool triggerTornado() {
		if (tornado.on || !fliers.empty()) return false;
		tornado = Tornado();
		tornado.on = true;
		tornado.x = creatures.empty() ? ofRandom(200.f, VW - 200.f) // sin animales (prueba con la tecla T): en cualquier lado
									  : ofClamp(creatures[static_cast<size_t>(ofRandom(static_cast<float>(creatures.size())))].x + ofRandom(-120.f, 120.f), 60.f, VW - 60.f);
		tornado.dir = ofRandom(1.f) < .5f ? 1.f : -1.f;
		tornado.seed = ofRandom(1000.f);
		tornado.T = tune.tornadoSeconds;
		return true;
	}

	// ------------------------------------------------------------------ dibujo
	void draw(bool debug) const {
		drawSky();
		drawSun();
		drawMountains(mountain[0], ofColor(120, 92, 92), ofColor(96, 124, 128));
		drawClouds();
		drawSilhouette();
		drawMountains(mountain[1], ofColor(146, 104, 72), ofColor(78, 112, 76));
		drawWater();
		drawTerrain();
		drawFliers(false); // animales detrás del cono
		drawTornado();
		for (const auto & p : plants)
			drawPlant(p); // solo acumula geometría
		flushLines(2.5f);
		flushTris();

		for (const auto & c : creatures)
			drawCreature(c);
		flushTris();
		flushLines(2.f);
		drawFliers(true); // animales delante del cono
		drawPuffs();
		flushTris();
		flushLines(2.f);
		drawRain();
		drawWind();
		drawSeeds();
		drawBolts();
		drawFire();

		if (flash > 0.f) {
			ofSetColor(255, 255, 255, static_cast<int>(90 * flash));
			ofDrawRectangle(0, 0, VW, VH);
		}
		if (debug) {
			ofPushStyle();
			ofNoFill();
			ofSetColor(0, 255, 120);
			if (silPresent)
				for (const auto & j : sil)
					ofDrawCircle(j.x, j.y, 8.f);
			ofPopStyle();
		}
	}

private:
	ofxBox2d box2d;
	ofxBox2dEdge ground;
	std::array<glm::vec2, J_COUNT> sil {};
	bool silPresent = false;
	static constexpr int kSeg[8][2] = { { J_LSH, J_LEL }, { J_LEL, J_LWR }, { J_RSH, J_REL }, { J_REL, J_RWR }, { J_LSH, J_RSH }, { J_LSH, J_LHIP }, { J_RSH, J_RHIP }, { J_LHIP, J_RHIP } };

	// Mallas reutilizables: cada capa del dibujo las llena, las dibuja de una vez y las vacía (una sola llamada a la GPU por capa).
	mutable ofMesh tri, lin, strip;
	ofMesh mountain[2];

	int speciesCount = 1; // cada 12 nacimientos aparece una especie nueva (hasta 6)
	float winHold = 0.f; // segundos seguidos con ambas barras llenas
	std::array<Cell, COLS> cells;
	std::array<float, COLS> cellY {};
	std::array<int, COLS> aliveCell {};
	std::vector<Plant> plants;
	std::vector<Creature> creatures;
	std::vector<Drop> drops;
	std::vector<Seed> seeds;
	std::vector<Bolt> bolts;
	std::vector<Splash> splashes;
	std::vector<Gust> gusts;
	static constexpr float kMeter = 30.f; // px por metro en ofxBox2d (las velocidades de Box2D van en m/s)
	Tornado tornado;
	std::vector<Flier> fliers;
	std::vector<Puff> puffs;
	float tornadoL = 0.f, boltTimer = 0.f; // tornadoL: intensidad visual 0..1
	int boltsLeft = 0;
	float gustAcc = 0;
	double clock = 0;
	float rainL = 0, sunL = 0, boltL = 0, windL = 0, windDir = 1.f;
	float rainAcc = 0, boltAcc = 0, stepAcc = 0, overflow = 0, flash = 0;

	static float bell(float v, float mu, float sigma) {
		const float z = (v - mu) / sigma;
		return std::exp(-z * z);
	}
	static ofColor mixc(const ofColor & a, const ofColor & b, float t) {
		ofColor r = a;
		r.lerp(b, ofClamp(t, 0.f, 1.f));
		return r;
	}
	// Elipse como abanico de triángulos dentro de una malla (círculos, hojas, animales, nubes, fuego...).
	static void fanE(ofMesh & m, float x, float y, float rx, float ry, const ofColor & c, int n) {
		const auto base = static_cast<ofIndexType>(m.getNumVertices());
		m.addVertex(glm::vec3(x, y, 0.f));
		m.addColor(c);
		for (int i = 0; i < n; ++i) {
			const float a = TWO_PI * i / n;
			m.addVertex(glm::vec3(x + std::cos(a) * rx, y + std::sin(a) * ry, 0.f));
			m.addColor(c);
		}
		for (int i = 0; i < n; ++i) {
			m.addIndex(base);
			m.addIndex(base + 1 + i);
			m.addIndex(base + 1 + (i + 1) % n);
		}
	}
	static void fan(ofMesh & m, float x, float y, float r, const ofColor & c, int n) {
		fanE(m, x, y, r, r, c, n);
	}
	static void tri3(ofMesh & m, const glm::vec2 & a, const glm::vec2 & b, const glm::vec2 & c, const ofColor & col) {
		const auto base = static_cast<ofIndexType>(m.getNumVertices());
		for (const auto & p : { a, b, c }) {
			m.addVertex(glm::vec3(p.x, p.y, 0.f));
			m.addColor(col);
		}
		m.addIndex(base);
		m.addIndex(base + 1);
		m.addIndex(base + 2);
	}
	static void ring(ofMesh & m, float x, float y, float r, const ofColor & c, int n) { // circunferencia (solo el borde)
		for (int i = 0; i < n; ++i)
			for (int k = 0; k < 2; ++k) {
				const float a = TWO_PI * ((i + k) % n) / n;
				m.addVertex(glm::vec3(x + std::cos(a) * r, y + std::sin(a) * r, 0.f));
				m.addColor(c);
			}
	}
	void beginTris() const {
		tri.clear();
		tri.setMode(OF_PRIMITIVE_TRIANGLES);
	}
	void beginLines() const {
		lin.clear();
		lin.setMode(OF_PRIMITIVE_LINES);
	}
	void flushTris() const {
		if (tri.getNumVertices() == 0) return;
		ofSetColor(255);
		tri.draw();
	}
	void flushLines(float width) const {
		if (lin.getNumVertices() == 0) return;
		ofSetLineWidth(width);
		ofSetColor(255);
		lin.draw();
	}
	template <class T>
	static void removeAt(std::vector<T> & v, size_t i) { // borra sin conservar el orden (O(1))
		if (i + 1 != v.size()) v[i] = std::move(v.back());
		v.pop_back();
	}
	static int cellOf(float x) {
		return ofClamp(static_cast<int>(x / VW * COLS), 0, COLS - 1);
	}
	float waterY() const {
		return ofMap(flood, 0.f, 1.f, 640.f, 440.f);
	}
	static void push(const std::shared_ptr<ofxBox2dCircle> & c, float ax, float dt) {
		auto v = c->getVelocity();
		c->setVelocity(ofClamp(v.x + ax * dt, -14.f, 14.f), v.y);
	}

	// Las semillas son livianas pero no flotan: caen a ~3 m/s (roce del aire) y el viento solo las desvía un poco.
	void driftSeeds(float ax, float dt) {
		for (auto & s : seeds) {
			const auto v = s.c->getVelocity();
			s.c->setVelocity(ofClamp((v.x + ax * tune.seedWind * dt) * .98f, -3.f, 3.f), (v.y - tune.seedFall * dt) * .98f);
		}
	}
	// Semillas: puntos amarillos con un pequeño halo (todas en un solo dibujo).
	void drawSeeds() const {
		if (seeds.empty()) return;
		beginTris();
		for (const auto & s : seeds) {
			const auto p = s.c->getPosition();
			fan(tri, p.x, p.y, 6.f, ofColor(255, 225, 80, 70), 8); // halo
			fan(tri, p.x, p.y, 2.6f, ofColor(255, 224, 70), 8); // semilla
		}
		flushTris();
	}

	void initState() {
		for (auto & d : drops)
			d.c->destroy();
		for (auto & s : seeds)
			s.c->destroy();
		drops.clear();
		seeds.clear();
		for (auto & f : fliers)
			f.c->destroy();
		fliers.clear();
		puffs.clear();
		tornado = Tornado();
		tornadoL = 0.f;
		boltsLeft = 0;
		plants.clear();
		creatures.clear();
		bolts.clear();
		splashes.clear();
		for (auto & c : cells)
			c = Cell {};
		for (int k = 0; k < 24; ++k)
			cells[static_cast<int>(ofRandom(COLS))].seedBank = 1.f; // semillas ocultas bajo la tierra
		aliveCell.fill(0);
		heat = tune.baseHeat;
		flood = 0.f;
		flora = fauna = life = winHold = 0.f;
		won = false;
		births = 0;
		fires = 0;
		overflow = 0.f;
		speciesCount = 1;
		alert.clear();
		gusts.clear();
	}

	// ---- física: lluvia y semillas
	void spawnDrop() {
		Drop d;
		d.c = std::make_shared<ofxBox2dCircle>();
		d.c->setPhysics(1.f, .15f, .1f);
		d.c->setup(box2d.getWorld(), ofRandom(-150.f, VW + 150.f), -12.f, 3.f);
		d.c->setVelocity(0.f, 5.f);
		drops.push_back(d);
	}
	void spawnSeed(float x, float y, float vx, float vy) {
		if (seeds.size() >= static_cast<size_t>(tune.maxSeeds)) return;
		Seed s;
		s.c = std::make_shared<ofxBox2dCircle>();
		s.c->setPhysics(.5f, .1f, .5f); // casi sin rebote
		s.c->setup(box2d.getWorld(), x, y, 3.f);
		s.c->setVelocity(vx, vy);
		seeds.push_back(s);
	}
	void addMoisture(int c, float amount) {
		cells[c].moisture += amount;
		if (cells[c].moisture > 1.f) {
			overflow += cells[c].moisture - 1.f;
			cells[c].moisture = 1.f;
		} // el sobrante alimenta la inundación
	}
	void processDrops(float dt) {
		const float wy = waterY();
		for (size_t i = 0; i < drops.size();) {
			const auto p = drops[i].c->getPosition();
			drops[i].age += dt;
			bool gone = drops[i].age > 14.f || p.y > VH + 20.f || p.x < -200.f || p.x > VW + 200.f;
			if (!gone && p.x > 0.f && p.x < VW) {
				if (p.y > terrainY(p.x) - 8.f) { // margen: el contacto con el terreno la frena antes de -3
					const float a = tune.dropMoisture;
					const int c = cellOf(p.x);
					addMoisture(c, a * .5f);
					if (c > 0) addMoisture(c - 1, a * .25f);
					if (c < COLS - 1) addMoisture(c + 1, a * .25f);
					splashes.push_back({ { p.x, p.y }, 0.f });
					gone = true;
				} else if (p.y > wy) {
					gone = true;
				}
			}
			if (gone) {
				drops[i].c->destroy();
				removeAt(drops, i);
			} else
				++i;
		}
	}
	void processSeeds(float dt) {
		const float wy = waterY();
		for (size_t i = 0; i < seeds.size();) {
			const auto p = seeds[i].c->getPosition();
			seeds[i].age += dt;
			const bool onGround = p.x > 0.f && p.x < VW && p.y > terrainY(p.x) - 8.f;
			bool gone = seeds[i].age > tune.seedLife || p.y > VH || p.x < -100.f || p.x > VW + 100.f || p.y > wy;
			if (!gone && onGround) {
				tryPlant(p.x); // en cuanto toca la tierra germina, si hay lugar (tryPlant respeta plantSpacing y descarta agua o fuego)
				gone = true;
			}
			if (gone) {
				seeds[i].c->destroy();
				removeAt(seeds, i);
			} else
				++i;
		}
	}
	void tryPlant(float x) {
		const int c = cellOf(x);
		if (cellY[c] > waterY() || cells[c].burn > 0.f) return; // cae en el agua o en el fuego: se pierde
		for (const auto & p : plants)
			if (!p.dead && std::fabs(p.x - x) < tune.plantSpacing) return;
		addPlant(x);
	}
	void addPlant(float x) {
		const auto vivas = std::count_if(plants.begin(), plants.end(), [](const Plant & q) { return !q.dead; });
		if (vivas >= tune.maxPlants) return; // el tope cuenta solo plantas vivas (las secas no ocupan lugar)
		Plant p;
		p.x = x;
		p.phase = ofRandom(TWO_PI);
		p.seedTimer = ofRandom(tune.seedMin, tune.seedMax);
		const float r = ofRandom(1.f);
		p.kind = (r < .5f) ? 0 : (r < .8f) ? 1
										   : 2; // pasto 50%, arbusto 30%, árbol 20%
		plants.push_back(p);
	}
	void spawnCreature(float x) {
		Creature c;
		c.x = x;
		c.dir = x < VW * .5f ? 1.f : -1.f;
		c.phase = ofRandom(TWO_PI);
		c.home = ofRandom(40.f, VW - 40.f);
		c.hue = ofRandom(255.f);
		creatures.push_back(c);
	}

	// ---- rayos
	void strike(bool nearHands = true) {
		float x = ofRandom(80.f, VW - 80.f);
		if (nearHands && silPresent && ofRandom(1.f) < .5f) // la mitad de los rayos del dios caen cerca de las manos
			x = ofClamp(sil[ofRandom(1.f) < .5f ? J_LWR : J_RWR].x + ofRandom(-120.f, 120.f), 30.f, VW - 30.f);
		const float gy = terrainY(x);
		Bolt b;
		glm::vec2 p(x + ofRandom(-60.f, 60.f), -10.f);
		b.pts.push_back(p);
		while (p.y < gy) {
			p.y = std::min(gy, p.y + ofRandom(25.f, 50.f));
			p.x += ofRandom(-25.f, 25.f);
			b.pts.push_back(p);
		}
		b.pts.back().x = x;
		bolts.push_back(b);
		++strikes;
		flash = 1.f;
		const int c0 = cellOf(x);
		const float wy = waterY();
		for (int k = -2; k <= 2; ++k) {
			const int i = c0 + k;
			if (i < 0 || i >= COLS) continue;
			auto & c = cells[i];
			if (c.moisture > .25f)
				c.fertility = std::min(1.f, c.fertility + .12f); // nitrógeno: suelo húmedo se fertiliza
			else if (aliveCell[i] > 0 && c.burn <= 0.f && cellY[i] <= wy)
				c.burn = 1.f; // suelo seco con plantas: incendio
			c.moisture = std::max(0.f, c.moisture - .05f);
		}
		creatures.erase(std::remove_if(creatures.begin(), creatures.end(), [&](const Creature & c) { return std::fabs(c.x - x) < 30.f; }), creatures.end());
	}

	// ---- modelo ecológico (10 veces por segundo)
	void stepLife(float dt) {
		heat += (tune.sunHeat * sunL - tune.coolRate * (heat - tune.baseHeat) - tune.rainCool * rainL) * dt;
		heat = ofClamp(heat, 0.f, 1.f);
		for (auto & c : cells) {
			const float shield = 1.f - tune.evapGreenShield * c.greenness; // la vegetación sombrea y retiene el agua
			c.moisture = std::max(0.f, c.moisture - (tune.evapBase + tune.evapHeat * heat * heat + tune.evapWind * windL) * shield * dt);
			if (windL > .3f) c.fertility = std::max(.05f, c.fertility - .004f * windL * dt); // el viento erosiona
		}
		for (int i = 0; i < COLS; ++i) { // escorrentía: el agua baja hacia el vecino más bajo
			int j = -1;
			float best = 0.f;
			if (i > 0 && cellY[i - 1] - cellY[i] > best) {
				best = cellY[i - 1] - cellY[i];
				j = i - 1;
			}
			if (i < COLS - 1 && cellY[i + 1] - cellY[i] > best) {
				best = cellY[i + 1] - cellY[i];
				j = i + 1;
			}
			if (j >= 0) {
				const float f = std::min(cells[i].moisture * .5f, tune.runoff * dt * best / 6.f);
				cells[i].moisture -= f;
				addMoisture(j, f);
			}
		}
		float sum = 0.f;
		for (const auto & c : cells)
			sum += c.moisture;
		avgMoist = sum / COLS;
		flood += overflow * tune.overflowToFlood;
		overflow = 0.f;
		flood = ofClamp(flood - (tune.floodDrain + tune.floodEvap * heat) * dt, 0.f, 1.f);
		const float wy = waterY();

		fires = 0; // fuego: dura ~5 s, se propaga a sectores secos con plantas
		for (int i = 0; i < COLS; ++i) {
			auto & c = cells[i];
			if (c.burn <= 0.f) continue;
			++fires;
			c.burn -= .2f * dt;
			c.moisture = std::max(0.f, c.moisture - .1f * dt);
			if (c.burn <= 0.f) {
				c.burn = 0.f;
				c.fertility = std::min(1.f, c.fertility + .12f);
			} // la ceniza fertiliza
			for (int d = -1; d <= 1; d += 2) {
				const int j = i + d;
				if (j >= 0 && j < COLS && cells[j].burn <= 0.f && cells[j].moisture < .3f && aliveCell[j] > 0 && ofRandom(1.f) < .35f * dt) cells[j].burn = 1.f;
			}
		}

		std::array<int, COLS> perCell {};
		biomass = 0.f;
		plantsAlive = 0;
		std::array<float, COLS> bioSector {}; // biomasa viva por sector
		for (auto & p : plants) {
			if (p.dead) {
				p.deadT += dt;
				continue;
			}
			const int c = cellOf(p.x);
			auto & cell = cells[c];
			const float m = cell.moisture;
			const float suit = bell(m, .55f, .4f) * bell(heat, .5f, .4f) * (.5f + cell.fertility);
			const float resistencia = p.kind == 2 ? .3f : p.kind == 1 ? .8f
																	  : 1.f; // un árbol aguanta unas 3 veces más que el pasto
			if (cellY[c] > wy)
				p.health -= .35f * dt * resistencia; // ahogada
			else if (cell.burn > 0.f)
				p.health -= 1.2f * dt * resistencia; // quemada
			else if (heat > .82f || m < .06f)
				p.health -= .07f * dt * resistencia; // sequía / calor extremo
			else {
				p.growth = std::min(1.f, p.growth + tune.plantGrow * suit * dt * tune.lifeSpeed);
				p.health = std::min(1.f, p.health + .03f * dt);
				cell.moisture = std::max(0.f, cell.moisture - .002f * p.growth * dt);
			}
			if (p.health <= 0.f) {
				p.dead = true;
				p.deadT = 0.f;
				cell.fertility = std::min(1.f, cell.fertility + .04f);
				continue;
			}
			++perCell[c];
			++plantsAlive;
			biomass += p.growth;
			bioSector[c] += p.growth;
			p.seedTimer -= dt * (1.f + windL) * tune.lifeSpeed;
			if (p.growth > tune.seedAdult && p.seedTimer <= 0.f) { // solo plantas adultas, y de a una cada tanto
				p.seedTimer = ofRandom(tune.seedMin, tune.seedMax);
				spawnSeed(p.x, terrainY(p.x) - p.growth * (p.kind == 2 ? 100.f : 30.f), ofRandom(-1.f, 1.f), -ofRandom(0.f, 1.5f));
			}
		}
		plants.erase(std::remove_if(plants.begin(), plants.end(), [](const Plant & p) { return p.dead && p.deadT > 12.f; }), plants.end());
		aliveCell = perCell;
		for (int i = 0; i < COLS; ++i) { // la tierra se pone verde donde crecen plantas (y un poco en los sectores vecinos)
			auto & s = cells[i];
			float t = bioSector[i];
			if (i > 0) t = std::max(t, .5f * bioSector[i - 1]);
			if (i < COLS - 1) t = std::max(t, .5f * bioSector[i + 1]);
			const float objetivo = ofClamp(t / 1.2f, 0.f, 1.f);
			s.greenness += (objetivo - s.greenness) * ofClamp((objetivo > s.greenness ? .6f : .08f) * dt, 0.f, 1.f);
			if (s.burn > 0.f) s.greenness = 0.f; // el fuego pela la tierra
		}
		for (int i = 0; i < COLS; ++i) { // semillas ocultas que despiertan con humedad y calor moderados
			auto & c = cells[i];
			if (c.seedBank > 0.f && c.moisture > .25f && heat > .2f && heat < .8f && cellY[i] <= wy && ofRandom(1.f) < .5f * dt) {
				addPlant((i + ofRandom(.2f, .8f)) * VW / COLS);
				c.seedBank = 0.f;
			}
		}

		// fauna: llega desde los bordes cuando hay comida y humedad
		if (creatures.size() < 2 && biomass > 1.2f && avgMoist > .15f && ofRandom(1.f) < .3f * dt) {
			const float edge = ofRandom(1.f) < .5f ? 15.f : VW - 15.f;
			spawnCreature(edge);
			spawnCreature(edge);
		}
		std::vector<Creature> born;
		for (auto & c : creatures) {
			c.age += dt * tune.lifeSpeed;
			c.energy -= (.03f + (heat > .85f ? .05f : 0.f)) * dt;
			c.repro -= dt * tune.lifeSpeed;
			c.turnT -= dt;
			const int ci = cellOf(c.x);
			if (cellY[ci] > wy) c.energy -= .5f * dt;
			if (cells[ci].burn > 0.f) c.energy -= 2.f * dt;
			// Cada criatura pastorea cerca de SU territorio y se separa de las demás: así se reparten por el paisaje.
			// Con hambre amplía el radio de búsqueda.
			const float radio = c.energy < .4f ? 500.f : 160.f;
			if (c.energy < tune.hungerOn)
				c.hungry = true; // con hambre: busca y come
			else if (c.energy >= tune.hungerOff)
				c.hungry = false; // saciado: ignora las plantas
			Plant * food = nullptr;
			float best = 300.f;
			if (c.hungry)
				for (auto & p : plants)
					if (!p.dead && p.growth > .3f && std::fabs(p.x - c.home) < radio) {
						const float d = std::fabs(p.x - c.x);
						if (d < best) {
							best = d;
							food = &p;
						}
					}
			const bool eating = food && best <= 12.f;
			float separacion = 0.f; // empuje para alejarse de las vecinas que están muy cerca
			for (const auto & o : creatures) {
				const float d = o.x - c.x;
				if (&o != &c && std::fabs(d) < 35.f) separacion += (d > 0.f ? -1.f : 1.f);
			}
			if (separacion != 0.f && !eating)
				c.dir = separacion > 0.f ? 1.f : -1.f;
			else if (food && !eating)
				c.dir = (food->x > c.x) ? 1.f : -1.f;
			else if (eating) {
				food->growth = std::max(0.f, food->growth - .04f * dt);
				c.energy = std::min(1.f, c.energy + .2f * dt);
			} else if (std::fabs(c.x - c.home) > 90.f)
				c.dir = (c.home > c.x) ? 1.f : -1.f; // sin comida: vuelve a su territorio
			else if (c.turnT <= 0.f) {
				c.dir = ofRandom(1.f) < .5f ? -1.f : 1.f;
				c.turnT = ofRandom(3.f, 8.f);
			}
			float nx = c.x + c.dir * (eating ? 0.f : 22.f + c.species * 3.f) * dt;
			const int ni = cellOf(nx);
			if (cellY[ni] > wy || cells[ni].burn > 0.f) {
				c.dir = -c.dir;
				nx = c.x;
			} // huyen del agua y del fuego
			c.x = ofClamp(nx, 8.f, VW - 8.f);
			if (!eating) c.phase += dt * 8.f;
			if (c.energy > tune.breedEnergy && c.age > 12.f && c.repro <= 0.f && creatures.size() + born.size() < static_cast<size_t>(tune.maxCreatures)) {
				Creature k = c;
				k.age = 0.f;
				k.energy = .5f;
				k.repro = ofRandom(tune.breedMin, tune.breedMax);
				k.x = c.x + ofRandom(-10.f, 10.f);
				k.home = ofClamp(c.home + ofRandom(-tune.homeSpread, tune.homeSpread), 40.f, VW - 40.f); // territorio cercano al de la madre (poco a poco se van repartiendo)
				k.hue = ofRandom(1.f) < .15f ? ofRandom(255.f) : std::fmod(c.hue + ofRandom(-20.f, 20.f) + 255.f, 255.f); // hereda el color con una variación (o sale uno nuevo)
				c.energy -= tune.breedCost;
				c.repro = ofRandom(tune.breedMin, tune.breedMax);
				++births;
				if (births % 12 == 0 && speciesCount < 6) k.species = speciesCount++;
				born.push_back(k);
			}
		}
		creatures.insert(creatures.end(), born.begin(), born.end());
		creatures.erase(std::remove_if(creatures.begin(), creatures.end(), [](const Creature & c) { return c.energy <= 0.f; }), creatures.end());
		creaturesAlive = static_cast<int>(creatures.size());

		// Barras: se acercan de a poco al nivel real (suben y bajan, nunca saltan). Ambas llenas 1 s seguido = ganaste.
		const float step = tune.barSpeed * dt;
		flora += ofClamp(ofClamp(plantsAlive / static_cast<float>(tune.maxPlants), 0.f, 1.f) - flora, -step, step);
		fauna += ofClamp(ofClamp(creaturesAlive / static_cast<float>(tune.maxCreatures), 0.f, 1.f) - fauna, -step, step);
		life = (flora + fauna) * .5f;
		if (!won) {
			winHold = (flora >= .999f && fauna >= .999f) ? winHold + dt : 0.f;
			won = winHold >= 1.f;
		}
		alert = (tornado.on || !fliers.empty()) ? "tornado" : fires > 0 ? "incendio"
			: flood > .15f												? "inundacion"
			: (heat > .8f && avgMoist < .2f)							? "sequia"
																		: "";
	}

	// ------------------------------------------------------------------ dibujo

	void gradientRect(float x, float y, float w, float h, const ofColor & top, const ofColor & bot) const {
		strip.clear();
		strip.setMode(OF_PRIMITIVE_TRIANGLE_STRIP);
		strip.addVertex(glm::vec3(x, y, 0.f));
		strip.addColor(top);
		strip.addVertex(glm::vec3(x + w, y, 0.f));
		strip.addColor(top);
		strip.addVertex(glm::vec3(x, y + h, 0.f));
		strip.addColor(bot);
		strip.addVertex(glm::vec3(x + w, y + h, 0.f));
		strip.addColor(bot);
		ofSetColor(255);
		strip.draw();
	}
	// Cápsula (segmento con extremos redondos) dentro de la malla de triángulos.
	void capsule(const glm::vec2 & a, const glm::vec2 & b, float w, const ofColor & c) const {
		fan(tri, a.x, a.y, w * .5f, c, 16);
		fan(tri, b.x, b.y, w * .5f, c, 16);
		const glm::vec2 d = b - a;
		const float len = glm::length(d);
		if (len < 1.f) return;
		const glm::vec2 n = glm::vec2(-d.y, d.x) * (w * .5f / len);
		tri3(tri, a + n, b + n, b - n, c);
		tri3(tri, a + n, b - n, a - n, c);
	}

	void drawSky() const {
		ofColor top = mixc(ofColor(206, 142, 96), ofColor(92, 156, 214), life), bot = mixc(ofColor(238, 196, 150), ofColor(196, 228, 240), life);
		top = mixc(top, ofColor(66, 72, 88), rainL * .75f);
		bot = mixc(bot, ofColor(96, 102, 118), rainL * .6f);
		bot = mixc(bot, ofColor(255, 170, 90), sunL * .35f);
		top = mixc(top, ofColor(88, 70, 62), tornadoL * .55f); // tornado: cielo sucio
		bot = mixc(bot, ofColor(120, 98, 84), tornadoL * .5f);
		gradientRect(0, 0, VW, VH, top, bot);
	}
	void drawSun() const {
		if (sunL < .01f) return;
		const float sx = 1060.f, sy = ofMap(sunL, 0.f, 1.f, 500.f, 140.f); // el sol sale y se pone con la intensidad
		beginTris();
		for (int i = 4; i >= 1; --i)
			fan(tri, sx, sy, 46.f + i * 26.f, ofColor(255, 220, 130, static_cast<int>(30 * sunL)), 16);
		fan(tri, sx, sy, 46.f, ofColor(255, 238, 170, static_cast<int>(255 * sunL)), 16);
		flushTris();
	}
	static ofMesh buildMountain(float base, float amp, float seed) {
		ofMesh m;
		m.setMode(OF_PRIMITIVE_TRIANGLE_STRIP);
		for (float x = 0.f; x <= VW; x += 20.f) {
			m.addVertex(glm::vec3(x, base - amp * ofNoise(x * .005f + seed), 0.f));
			m.addVertex(glm::vec3(x, VH, 0.f));
		}
		return m;
	}
	void drawMountains(const ofMesh & m, const ofColor & dead, const ofColor & lush) const {
		ofSetColor(mixc(mixc(dead, lush, life), ofColor(70, 74, 86), rainL * .4f));
		m.draw();
	}
	void drawClouds() const {
		if (rainL < .02f) return;
		const ofColor col(58, 62, 78, static_cast<int>(200 * rainL));
		beginTris();
		for (int i = 0; i < 10; ++i) {
			const float x = std::fmod(i * 170.f + static_cast<float>(clock) * 8.f * windDir + 2000.f, VW + 300.f) - 150.f, y = 40.f + (i % 3) * 32.f;
			for (int k = 0; k < 4; ++k)
				fan(tri, x + k * 38.f, y + (k % 2) * 10.f, 54.f + (i % 3) * 12.f, col, 16);
		}
		flushTris();
	}
	void drawWater() const {
		if (flood < .002f) return;
		const float wy = waterY();
		ofSetColor(60, 110, 170, 170);
		ofDrawRectangle(0.f, wy, VW, VH - wy);
		ofSetColor(190, 220, 255, 120);
		ofPolyline w;
		for (float x = 0.f; x <= VW; x += 16.f)
			w.addVertex(x, wy + 2.f * std::sin(x * .04f + static_cast<float>(clock) * 2.f));
		ofSetLineWidth(2.f);
		w.draw();
	}
	void drawTerrain() const {
		strip.clear();
		strip.setMode(OF_PRIMITIVE_TRIANGLE_STRIP);
		for (int k = 0; k <= COLS; ++k) {
			const float x = k * VW / COLS;
			const Cell & a = cells[std::max(0, k - 1)];
			const Cell & b = cells[std::min(COLS - 1, k)];
			const float mo = (a.moisture + b.moisture) * .5f, fe = (a.fertility + b.fertility) * .5f, bu = std::max(a.burn, b.burn), ve = (a.greenness + b.greenness) * .5f;
			ofColor c = mixc(ofColor(184, 134, 88), ofColor(98, 74, 52), mo); // seco -> mojado
			c = mixc(c, ofColor(92, 128, 62), ofClamp(fe - .25f, 0.f, 1.f) * .5f); // fértil -> un poco verdoso
			c = mixc(c, ofColor(70, 138, 52), ve * .9f); // con plantas creciendo -> verde
			c = mixc(c, ofColor(20, 16, 14), bu); // quemado
			strip.addVertex(glm::vec3(x, terrainY(x), 0.f));
			strip.addColor(c);
			strip.addVertex(glm::vec3(x, VH, 0.f));
			strip.addColor(mixc(c, ofColor(30, 22, 18), .55f));
		}
		ofSetColor(255);
		strip.draw();
	}

	void addSeg(const glm::vec2 & a, const glm::vec2 & b, const ofColor & c) const {
		lin.addVertex(glm::vec3(a.x, a.y, 0.f));
		lin.addColor(c);
		lin.addVertex(glm::vec3(b.x, b.y, 0.f));
		lin.addColor(c);
	}
	glm::vec2 stem(float x, float y, float h, float bias, float phase, float width, const ofColor & col) const {
		glm::vec2 p(x, y);
		for (int s = 1; s <= 5; ++s) {
			const float t = s / 5.f;
			const float ang = -HALF_PI + bias * t + std::sin(static_cast<float>(clock) * 1.6f + phase + t * 2.f) * (.06f + .22f * windL) * t + windDir * windL * .6f * t;
			const glm::vec2 q = p + glm::vec2(std::cos(ang), std::sin(ang)) * (h / 5.f);
			addSeg(p, q, col);
			if (width > 3.f) {
				addSeg(p + glm::vec2(1.5f, 0.f), q + glm::vec2(1.5f, 0.f), col);
				addSeg(p - glm::vec2(1.5f, 0.f), q - glm::vec2(1.5f, 0.f), col);
			}
			p = q;
		}
		return p;
	}
	void drawPlant(const Plant & p) const {
		const float g = p.growth;
		if (g < .03f) return;
		const float y = terrainY(p.x);
		const ofColor col = p.dead ? ofColor(110, 84, 56) : mixc(ofColor(158, 150, 72), ofColor(58, 142, 70), p.health);
		const float droop = p.dead ? (p.phase > 3.f ? 1.1f : -1.1f) : 0.f;
		if (p.kind == 0) {
			for (int k = -1; k <= 1; ++k)
				stem(p.x + k * 4.f, y, 22.f * g * (1.f - .2f * std::abs(k)), droop + k * .35f, p.phase + k, 2.f, col);
		} else if (p.kind == 1) {
			const auto e = stem(p.x, y, 34.f * g, droop, p.phase, 2.f, col);
			for (int k = 0; k < 3; ++k)
				fan(tri, e.x + (k - 1) * 5.f, e.y + k % 2 * 6.f, 5.f + 5.f * g, col, 10);
		} else {
			const auto e = stem(p.x, y, 100.f * g, droop * .5f, p.phase, 4.f, ofColor(96, 68, 44));
			if (!p.dead)
				for (int k = 0; k < 3; ++k)
					fan(tri, e.x + (k - 1) * 16.f, e.y + std::abs(k - 1) * 9.f, 18.f + 16.f * g, col, 10);
		}
	}
	void drawCreature(const Creature & c) const {
		const float y = terrainY(c.x), hop = std::fabs(std::sin(c.phase)) * 4.f, s = 1.f + .12f * c.species;
		ofColor col;
		col.setHsb(c.hue, 170, 210); // cada animal tiene su color
		const float x = c.x, by = y - 8.f * s - hop;
		fanE(tri, x, by, 9.f * s, 5.5f * s, col, 16); // cuerpo
		fan(tri, x + c.dir * 10.f * s, by - 3.f * s, 4.5f * s, col, 16); // cabeza
		fan(tri, x + c.dir * 12.f * s, by - 4.f * s, 1.2f, ofColor(20), 16); // ojo
		const float sw = std::sin(c.phase) * 3.f;
		addSeg({ x - 4.f, by + 4.f * s }, { x - 4.f + sw, y }, col);
		addSeg({ x + 4.f, by + 4.f * s }, { x + 4.f - sw, y }, col);
	}
	void drawRain() const {
		if (drops.empty() && splashes.empty()) return;
		beginLines();
		const ofColor dropCol(170, 200, 255, 200), splashCol(190, 220, 255, 140);
		for (const auto & d : drops) {
			const auto p = d.c->getPosition();
			const auto v = d.c->getVelocity();
			const glm::vec2 n = glm::normalize(glm::vec2(v.x, v.y) + glm::vec2(.001f, .001f));
			addSeg({ p.x, p.y }, { p.x - n.x * 9.f, p.y - n.y * 9.f }, dropCol);
		}
		for (const auto & s : splashes)
			ring(lin, s.p.x, s.p.y, s.age * 40.f, splashCol, 16);
		flushLines(1.5f);
	}
	void drawBolts() const {
		for (const auto & b : bolts) {
			const int a = static_cast<int>(255 * (1.f - b.age / .45f));
			ofPolyline pl;
			for (const auto & p : b.pts)
				pl.addVertex(p.x, p.y);
			ofSetLineWidth(8.f);
			ofSetColor(150, 170, 255, a / 3);
			pl.draw();
			ofSetLineWidth(2.5f);
			ofSetColor(255, 255, 255, a);
			pl.draw();
		}
	}
	void drawFire() const {
		beginTris();
		for (int i = 0; i < COLS; ++i) {
			if (cells[i].burn <= 0.f) continue;
			const float cx = (i + .5f) * VW / COLS, y = cellY[i];
			for (int k = 0; k < 4; ++k) {
				const float h = 10.f + 16.f * ofNoise(static_cast<float>(clock) * 5.f + i * 3.f + k), x = cx + (k - 1.5f) * 5.f;
				fan(tri, x, y - h * .5f, h * .5f, ofColor(255, 110 + k * 20, 30, static_cast<int>(210 * cells[i].burn)), 16);
				fan(tri, x, y - h * .35f, h * .25f, ofColor(255, 220, 90, static_cast<int>(180 * cells[i].burn)), 16);
			}
		}
		flushTris();
	}
	void drawSilhouette() const {
		if (!silPresent) return;
		const float sw = glm::distance(sil[J_LSH], sil[J_RSH]);
		beginTris();
		const ofColor aura(255, 236, 190, 26), body(18, 14, 28, 235); // aura divina y cuerpo
		for (const auto & s : kSeg)
			capsule(sil[s[0]], sil[s[1]], sw * .55f, aura);
		fan(tri, sil[J_NOSE].x, sil[J_NOSE].y, sw * .75f, aura, 16);
		for (const auto & s : kSeg)
			capsule(sil[s[0]], sil[s[1]], sw * .32f, body);
		tri3(tri, sil[J_LSH], sil[J_RSH], sil[J_RHIP], body);
		tri3(tri, sil[J_LSH], sil[J_RHIP], sil[J_LHIP], body);
		fan(tri, sil[J_NOSE].x, sil[J_NOSE].y, sw * .42f, body, 16);
		flushTris();
	}
	std::vector<int> fireCandidates() const { // sectores con plantas vivas, secos al aire libre y sin fuego
		std::vector<int> v;
		for (int i = 0; i < COLS; ++i)
			if (aliveCell[i] > 0 && cells[i].burn <= 0.f && cellY[i] <= waterY()) v.push_back(i);
		return v;
	}

	// ---- tornado (Box2D)
	// El animal capturado deja de ser un dibujo sobre el terreno y pasa a ser un ofxBox2dCircle. Mientras el tornado lo sostiene
	// se le da aceleración como al viento (setVelocity): orbita un centro que SUBE, con una pequeña compensación de gravedad.
	// Al soltarlo, Box2D hace el resto: lo lanza con la velocidad que llevaba, cae, choca con el terreno y ahí muere.
	// Medio ancho del cono a una altura h sobre la base: angosto abajo, ancho arriba.
	float coneHalf(float h) const { return 7.f + 105.f * ofClamp(h / tune.tornadoHeight, 0.f, 1.1f); }

	void capture(const Creature & c) {
		Flier f;
		f.who = c;
		const float s = 1.f + .12f * c.species;
		f.c = std::make_shared<ofxBox2dCircle>();
		f.c->setPhysics(1.f, .25f, .3f);
		f.c->setup(box2d.getWorld(), c.x, terrainY(c.x) - 10.f, 6.f * s);
		f.c->setVelocity(0.f, -3.f); // brinco inicial
		f.h = 6.f;
		f.hMax = ofRandom(.45f, .9f) * tune.tornadoHeight; // hasta dónde sube
		f.rise = ofRandom(90.f, 150.f); // px/s
		f.rf = ofRandom(.45f, .85f); // qué parte del ancho del cono recorre su órbita
		f.theta = ofRandom(TWO_PI);
		f.omega = tune.flierOmega * ofRandom(.85f, 1.15f);
		f.hold = ofRandom(2.f, 3.6f); // cuánto lo sostiene antes de soltarlo
		f.spinRate = ofRandom(7.f, 12.f);
		fliers.push_back(f);
	}

	void updateTornado(float dt) {
		if (tornado.on) {
			tornado.t += dt;
			tornado.str = ofClamp(std::min(tornado.t, tornado.T - tornado.t) / .7f, 0.f, 1.f);
			// Rumbo seudoaleatorio: la velocidad horizontal sigue un noise suave (con un sesgo inicial), así cambia de dirección sin saltos.
			tornado.vx = tune.tornadoSpeed * ofClamp(.6f * tornado.dir + 1.1f * ofSignedNoise(tornado.seed, tornado.t * 1.1f), -1.f, 1.f);
			tornado.x = ofClamp(tornado.x + tornado.vx * dt, 40.f, VW - 40.f);
			if (tornado.x <= 40.f)
				tornado.dir = 1.f; // al llegar a un borde, el sesgo lo devuelve hacia adentro
			else if (tornado.x >= VW - 40.f)
				tornado.dir = -1.f;
			if (tornado.str > .4f) // solo absorbe a los animales que están pegados al cono
				for (size_t i = 0; i < creatures.size() && fliers.size() < static_cast<size_t>(tune.maxFliers);) {
					if (std::fabs(creatures[i].x - tornado.x) < tune.tornadoCapture) {
						capture(creatures[i]);
						removeAt(creatures, i);
					} else
						++i;
				}
			if (tornado.t >= tornado.T) tornado.on = false;
		}
		tornadoL = tornado.on ? tornado.str : std::max(0.f, tornadoL - dt * 1.5f);
	}

	// Mientras lo sostiene, cada animal sigue un punto que recorre una elipse MUY achatada dentro del cono (x = cos, y = poco, z = sin):
	// se ve ir de derecha a izquierda y volver por detrás, como en 3D. El cuerpo es de Box2D: un resorte-amortiguador le da la
	// aceleración hacia ese punto (setVelocity, como el viento) y se compensa la gravedad. Al soltarlo, Box2D hace el resto.
	void updateFliers(float dt) {
		const float g = 14.f * kMeter; // la gravedad de setup() (14 m/s²) en px/s²
		for (size_t i = 0; i < fliers.size();) {
			auto & f = fliers[i];
			f.age += dt;
			f.ang += f.spinRate * dt;
			bool dead = false;
			if (!f.released) {
				if (!tornado.on || f.age > f.hold) {
					f.released = true; // sale disparado con la velocidad que llevaba (hacia la izquierda o la derecha)
					f.z = 1.f;
				} else {
					f.h = std::min(f.hMax, f.h + f.rise * dt);
					f.theta += f.omega * dt;
					const float base = terrainY(tornado.x);
					const float R = std::max(6.f, f.rf * coneHalf(f.h)); // las vueltas se achican hacia el suelo
					const float ry = .2f * R + 2.f; // órbita achatada
					const glm::vec2 target(tornado.x + R * std::cos(f.theta), base - f.h + ry * std::sin(f.theta));
					const glm::vec2 targetV(tornado.vx - R * f.omega * std::sin(f.theta), ry * f.omega * std::cos(f.theta) - (f.h < f.hMax ? f.rise : 0.f));
					f.z = std::sin(f.theta);
					const auto p = f.c->getPosition();
					const auto vm = f.c->getVelocity();
					const glm::vec2 v(vm.x * kMeter, vm.y * kMeter);
					glm::vec2 a = 140.f * (target - glm::vec2(p.x, p.y)) + 22.f * (targetV - v);
					a.y -= g; // contrarresta la gravedad mientras lo sostiene
					const glm::vec2 nv = v + a * dt;
					f.c->setVelocity(ofClamp(nv.x / kMeter, -22.f, 22.f), ofClamp(nv.y / kMeter, -22.f, 22.f));
				}
			} else {
				f.relAge += dt;
				const auto p = f.c->getPosition();
				const bool offscreen = p.x < -80.f || p.x > VW + 80.f || p.y > VH + 40.f;
				const bool inWater = p.y > waterY();
				const bool landed = f.relAge > .35f && p.x > 0.f && p.x < VW && p.y > terrainY(p.x) - 14.f;
				dead = offscreen || inWater || landed || f.relAge > 8.f; // al caer, muere
				if (dead && !offscreen) puffs.push_back({ { p.x, p.y }, 0.f });
			}
			if (dead) {
				f.c->destroy();
				removeAt(fliers, i);
			} else
				++i;
		}
		for (auto & p : puffs)
			p.age += dt;
		puffs.erase(std::remove_if(puffs.begin(), puffs.end(), [](const Puff & p) { return p.age > .9f; }), puffs.end());
	}

	// Cono de rayitas blancas horizontales (como el boceto): una fila por altura, más ancha arriba y con la punta en el suelo.
	// En cada fila las rayitas giran hacia la izquierda, dando vueltas dentro del ancho del cono.
	void drawTornado() const {
		if (tornadoL < .01f) return;
		const float al = tornadoL, tt = static_cast<float>(clock);
		const float base = terrainY(tornado.x), H = tune.tornadoHeight, top = base - H;
		const int N = 28;
		const float lean = ofClamp(tornado.vx / tune.tornadoSpeed, -1.f, 1.f) * 40.f; // se inclina hacia donde avanza
		auto cx = [&](float t) { return tornado.x + lean * (1.f - t) + std::sin(tt * 2.2f + t * 5.f) * 8.f * (1.f - t); }; // t: 0 arriba, 1 en el suelo
		auto hash = [](int a, int b) {
			const float v = std::sin(a * 127.1f + b * 311.7f) * 43758.5453f;
			return v - std::floor(v);
		};
		beginTris();
		for (int j = 0; j < N; ++j) {
			const float t = (j + .5f) / N, y = top + (base - top) * t;
			const float hwj = coneHalf((1.f - t) * H), W = 2.f * hwj, x0 = cx(t) - hwj;
			const float thick = 2.f + 2.f * (1.f - t), r = thick * .5f; // más gruesas arriba
			const int nd = std::min(6, 2 + static_cast<int>(W / 60.f));
			const float off = -tt * 1.6f * hwj * (.8f + .4f * hash(j, 99)); // hacia la izquierda; cada fila a su ritmo
			const ofColor col(240, 244, 246, static_cast<int>(235 * al));
			for (int i = 0; i < nd; ++i) {
				const float len = std::min(W * .7f, std::max(8.f, (.12f + .22f * hash(j, i + 50)) * W));
				const float p = std::fmod(std::fmod(hash(j, i) * W + off, W) + W, W); // posición de la rayita en la fila (circular)
				if (p + len <= W) {
					capsule({ x0 + p + r, y }, { x0 + p + len - r, y }, thick, col);
				} else { // se sale por un borde y reaparece por el otro
					if (W - p > 2.f * r) capsule({ x0 + p + r, y }, { x0 + W - r, y }, thick, col);
					const float rest = p + len - W;
					if (rest > 2.f * r) capsule({ x0 + r, y }, { x0 + rest - r, y }, thick, col);
				}
			}
		}
		flushTris();
	}
	void drawFlier(const Flier & f) const {
		const auto p = f.c->getPosition();
		const Creature & c = f.who;
		const float depth = f.released ? 1.f : f.z; // -1 detrás del cono .. 1 delante
		const float s = (1.f + .12f * c.species) * (1.f + .2f * depth); // más grande cuando pasa por delante
		ofColor col;
		col.setHsb(c.hue, 170, 210);
		if (depth < 0.f) col = mixc(col, ofColor(90, 80, 84), .4f * -depth); // detrás: más oscuro, visto a través del cono
		const float ca = std::cos(f.ang), sa = std::sin(f.ang);
		auto rot = [&](float x, float y) { return glm::vec2(p.x + x * ca - y * sa, p.y + x * sa + y * ca); };
		fan(tri, p.x, p.y, 7.f * s, col, 16); // cuerpo
		const glm::vec2 h = rot(c.dir * 10.f * s, -3.f * s), e = rot(c.dir * 12.f * s, -4.f * s);
		fan(tri, h.x, h.y, 4.5f * s, col, 16); // cabeza
		fan(tri, e.x, e.y, 1.2f, ofColor(20), 16); // ojo
		const float fl = std::sin(f.ang * 2.f) * 4.f; // patas que patalean
		addSeg(rot(-4.f, 4.f * s), rot(-4.f + fl, 13.f * s), col);
		addSeg(rot(4.f, 4.f * s), rot(4.f - fl, 13.f * s), col);
	}
	void drawFliers(bool front) const { // front = los que están delante del cono (o ya soltados)
		beginTris();
		beginLines();
		for (const auto & f : fliers)
			if ((f.released || f.z >= 0.f) == front) drawFlier(f);
		flushTris();
		flushLines(2.f);
	}
	void drawPuffs() const {
		if (puffs.empty()) return;
		beginTris();
		for (const auto & p : puffs) {
			const float k = p.age / .9f;
			fan(tri, p.pos.x, p.pos.y, 6.f + 22.f * k, ofColor(150, 120, 90, static_cast<int>(150 * (1.f - k))), 12);
		}
		flushTris();
	}
	void updateGusts(float dt) {
		gustAcc += windL * 45.f * dt; // rachas por segundo
		while (gustAcc >= 1.f) {
			gustAcc -= 1.f;
			if (gusts.size() < 140) gusts.push_back({ windDir > 0.f ? -80.f : VW + 80.f, ofRandom(30.f, 540.f), windDir, ofRandom(550.f, 850.f), ofRandom(50.f, 110.f) });
		}
		for (auto & g : gusts)
			g.x += g.dir * g.speed * dt;
		gusts.erase(std::remove_if(gusts.begin(), gusts.end(), [](const Gust & g) { return g.x < -200.f || g.x > VW + 200.f; }), gusts.end());
	}
	void drawWind() const {
		if (gusts.empty()) return;
		beginLines();
		for (const auto & g : gusts) { // línea horizontal: brillante adelante y desvanecida en la cola
			lin.addVertex(glm::vec3(g.x, g.y, 0.f));
			lin.addColor(ofColor(235, 242, 255, 150));
			lin.addVertex(glm::vec3(g.x - g.dir * g.len, g.y, 0.f));
			lin.addColor(ofColor(235, 242, 255, 0));
		}
		flushLines(2.f);
	}
};