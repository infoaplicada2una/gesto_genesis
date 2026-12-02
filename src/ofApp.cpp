#include "ofApp.h"
#include <GLFW/glfw3.h>
#include <thread>

namespace {
// Los tokens del contrato (sequia, inundacion...) se guardan sin tilde; para mostrar o para el
// prompt se escriben bien. El modelo imita el estilo del texto que recibe: si le llega sin tildes, responde sin tildes.
std::string pretty(const std::string & token) {
	if (token == "sequia") return "sequía";
	if (token == "inundacion") return "inundación";
	return token;
}
std::string pct(float v) { return ofToString(static_cast<int>(std::round(ofClamp(v, 0.f, 1.f) * 100.f))) + "%"; }

// Barra de estado horizontal que se llena de izquierda a derecha: nombre a la izquierda y, con showPct, el porcentaje a la derecha.
// La usan los eventos (lluvia, sol...) y el progreso (flora, fauna) para verse iguales.
void drawStatusBar(const TextStyle & text, const std::string & label, float v, float bx, float by, bool showPct = false) {
	v = ofClamp(v, 0.f, 1.f);
	ofSetColor(255, 255, 255, 60);
	ofDrawRectangle(bx + 50.f, by - 8.f, 100.f, 8.f);
	ofSetColor(255, 220, 120, 230);
	ofDrawRectangle(bx + 50.f, by - 8.f, 100.f * v, 8.f);
	ofSetColor(255, 255, 255, 220);
	text.drawSmall(label, bx, by);
	if (showPct) text.drawSmall(pct(v), bx + 158.f, by); // el % va a la derecha de la barra
}

std::string wrapPx(const ofTrueTypeFont & font, const std::string & text, float maxWidth, int maxLines) {
	std::string out, line;
	int lines = 1;
	for (const auto & word : ofSplitString(text, " ", true, true)) {
		const std::string next = line.empty() ? word : line + " " + word;
		if (!line.empty() && font.stringWidth(next) > maxWidth) {
			if (lines >= maxLines) break;
			out += line + "\n";
			line = word;
			++lines;
		} else
			line = next;
	}
	return out + line;
}

std::string cambio(int v) { return (v >= 0 ? "+" : "") + ofToString(v); }

// Rechaza mensajes que contradicen un evento en curso, predicen el futuro o dan órdenes. Se reintenta con el estado actual.
const char * rechazo(std::string texto, const NatureEvents & ev, bool catastrofe) {
	for (auto & c : texto)
		if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
	auto contiene = [&](std::initializer_list<const char *> palabras) {
		for (auto p : palabras)
			if (texto.find(p) != std::string::npos) return true;
		return false;
	};
	const bool lluvia = ev.active[0] || ev.level[0] > .3f, sol = ev.active[1] || ev.level[1] > .3f;
	if (!catastrofe) { // una catástrofe puede nombrar nubes, oscuridad, etc.
		if (sol && !lluvia && contiene({ "se oculta", "se esconde", "nube", "nubl", "frío", "frio", "helad", "oscur", "refresca" }))
			return "contradice al sol";
		if (lluvia && contiene({ "lluvia seca", "lluvia reseca", "abrasa", "despejad", "sin lluvia", "no llueve" }))
			return "contradice a la lluvia";
	}
	if (contiene({ "pronto", "mañana", "algún día", "algun dia", "tal vez", "quizá", "próximamente", "deja que", "detén", "no dejes", "debes", "cuida ", "evita" }))
		return "predice o aconseja";
	for (const std::string & fin : { std::string("r\xC3\xA1"), std::string("r\xC3\xA1n") }) // futuro: -rá / -rán (será, crecerán)
		for (size_t pos = texto.find(fin); pos != std::string::npos; pos = texto.find(fin, pos + 1)) {
			const size_t sig = pos + fin.size();
			if (sig >= texto.size() || !(std::isalpha(static_cast<unsigned char>(texto[sig])) || static_cast<unsigned char>(texto[sig]) >= 0x80)) return "usa el futuro";
		}
	return nullptr;
}

}

void ofApp::setup() {
	ofSetFrameRate(60);
	ofSetVerticalSync(true);
	ofSetCircleResolution(16);
	ofSetWindowTitle("Gesto Génesis");
	text.setup("noto-serif.ttf");
	int port = 9000;
	try {
		if (ofFile::doesFileExist(ofToDataPath("nature-config.json"))) {
			const auto cfg = ofLoadJson("nature-config.json");
			pose.holdSeconds = cfg.value("hold_s", .8f);
			port = cfg.value("osc_port", 9000);
			askEvery = cfg.value("ask_every_s", 25.f);
			if (cfg.contains("min_duration_s")) {
				for (int i = 0; i < 4; ++i) {
					events.minDuration[i] = cfg["min_duration_s"].at(i).get<float>();
				}
			}
			hintAfter = cfg.value("hint_after_s", 10.f);
			catCooldown = cfg.value("catastrophe_cooldown_s", 20.f);
			catChance = cfg.value("catastrophe_chance", .5f);
		}
	} catch (const std::exception & exc) {
		ofLogWarning("config") << exc.what();
	}
	pose.setup(port);
	world.setup();
	sound.setup();
	try { // El LLM es opcional: si falla, la instalación sigue funcionando sin narración.
		const auto config = ofLoadJson("connection.json");
		url = config.at("ollama_url").get<std::string>();
		modelId = config.at("model").get<std::string>();
		threads = config.value("threads", 0);
		if (threads <= 0) // 0 = automático: la mitad de los núcleos lógicos menos uno, así Ollama no deja sin CPU a MediaPipe ni a esta app
			threads = std::max(2, static_cast<int>(std::thread::hardware_concurrency()) / 2 - 1);
		systemPrompt = ofBufferFromFile("nature-prompt.txt").getText();
		if (systemPrompt.empty()) throw std::runtime_error("Falta bin/data/nature-prompt.txt");
		ofAddListener(llm.response, this, &ofApp::response);
		ofAddListener(llm.error, this, &ofApp::error);
		llm.setup(url);
		initialized = true;
		connect();
	} catch (const std::exception & exc) {
		detail = exc.what();
		status = "LLM desactivado: revisar bin/data (E copia el error)";
		ofLogError("llm") << detail;
	}
}

void ofApp::connect() {
	if (!initialized || pending) return;
	status = "Conectando con Ollama...";
	pending = llm.listModels();
}

void ofApp::update() {
	if (esperaMonitor > 0 && --esperaMonitor == 0) ofSetFullscreen(true);
	const double now = ofGetElapsedTimef();
	const float dt = std::min(.05f, static_cast<float>(ofGetLastFrameTime()));
	llm.update();
	pose.update(now);
	const PoseId confirmed = pose.confirmed();
	if (confirmed != lastPose) {
		if (NatureEvents::eventOf(confirmed) >= 0) eventEdge = true;
		lastPose = confirmed;
	}
	events.update(confirmed, now, dt);
	for (int i = 0; i < 4; ++i)
		usage[i] += events.level[i] * dt;
	world.setBody(pose.screenJoints(skyRect), pose.present());
	world.update(dt, now, events);
	NatureEvents forSound = events; // el tornado solo suena como viento: no sopla en el mundo
	if (world.tornadoBusy()) {
		forSound.nature[static_cast<int>(Ev::Wind)] = std::max(forSound.nature[static_cast<int>(Ev::Wind)], world.tornadoStrength());
		forSound.windDir = world.tornadoDir();
	}
	sound.update(now, dt, forSound, world.strikes);
	wonAt = !world.won ? -1.0 : wonAt < 0 ? now
										  : wonAt;
	// Pista: pose neutral confirmada de forma continua durante hintAfter segundos
	if (confirmed == PoseId::Neutral && (pose.present() || pose.forced != PoseId::Absent)) {
		if (neutralSince < 0) neutralSince = now;
	} else
		neutralSince = -1;
	const bool showHint = !world.won && neutralSince >= 0 && now - neutralSince >= hintAfter && now - noticeAt > 9.0;
	if (showHint) hint = pickHint(); // se actualiza mientras se muestra; al desvanecerse conserva el último texto
	hintAlpha += ofClamp((showHint ? 1.f : 0.f) - hintAlpha, -dt / .6f, dt / .6f); // fundido de 0.6 s
	if (world.alert != lastAlert) {
		if (!world.alert.empty()) alertEdge = true;
		lastAlert = world.alert;
	}
	maybeAsk(now);
}

// CUÁNDO CONSULTAR AL MODELO: nunca en cada cuadro. Un pedido por vez, con tiempos mínimos.
void ofApp::maybeAsk(double now) {
	if (!initialized || pending || world.won) return;
	const double since = now - lastAsk;
	const bool alert = alertEdge && since > 10.0; // alerta recién empezada (sequía, inundación, incendio o tornado)
	const bool event = eventEdge && since > askEvery; // el dios confirmó un gesto nuevo
	const bool beat = since > 60.0; // latido: el mundo habla de vez en cuando
	const bool retry = rejected > 0 && rejected <= (quickRetry ? 6 : 3) && since > (quickRetry ? 1.5 : 6.0);
	const bool cata = since > 2.0 && now - lastCatastrophe > catCooldown && !world.tornadoBusy(); // el ritmo lo marca catCooldown
	if (alert || event || beat || retry || cata) ask(now);
}

void ofApp::ask(double now) {
	// ¿La naturaleza puede enviar una catástrofe ahora? El azar y los topes los pone el código; el modelo elige cuál y la narra.
	allowedCat.clear();
	if (!world.won && now - lastCatastrophe > catCooldown && !world.tornadoBusy() && ofRandom(1.f) < catChance) {
		std::vector<std::string> opts = { "rayos" };
		if (world.flood <= .5f) opts.push_back("inundacion");
		if (world.canFire()) opts.push_back("incendio");
		if (world.canTornado()) opts.push_back("tornado");
		for (size_t i = opts.size(); i > 1; --i) // orden al azar: el modelo no favorece siempre la primera
			std::swap(opts[i - 1], opts[static_cast<size_t>(ofRandom(static_cast<float>(i)))]);
		for (size_t i = 0; i < opts.size(); ++i)
			allowedCat += (i ? ", " : "") + opts[i];
	}
	ofJson options = { { "temperature", .4 + .15 * std::min(rejected, 4) }, { "top_p", .8 }, { "num_predict", 160 }, { "num_ctx", 4096 } }; // más rechazos seguidos = más variación
	options["num_thread"] = threads; // dejarle CPU a MediaPipe y a openFrameworks
	ofJson request = { { "model", modelId }, { "stream", false }, { "format", "json" }, { "keep_alive", "30m" }, // el modelo queda cargado: sin trabas por recargarlo
		{ "options", options },
		{ "messages", ofJson::array({ { { "role", "system" }, { "content", systemPrompt } }, { { "role", "user" }, { "content", describeState() } } }) } };
	pending = llm.chat(request);
	if (pending) {
		lastAsk = now;
		alertEdge = eventEdge = false;
		prevMoist = world.avgMoist;
		prevHeat = world.heat;
		prevPlants = world.plantsAlive;
		prevCreatures = world.creaturesAlive;
		status = "La naturaleza piensa...";
	}
}

// Precarga el modelo y el prompt del sistema con las MISMAS opciones que ask(), para que la primera consulta real ya lo encuentre listo.
void ofApp::warmUp() {
	ofJson options = { { "temperature", .4 }, { "top_p", .8 }, { "num_predict", 1 }, { "num_ctx", 4096 } };
	options["num_thread"] = threads;
	ofJson request = { { "model", modelId }, { "stream", false }, { "keep_alive", "30m" },
		{ "options", options },
		{ "messages", ofJson::array({ { { "role", "system" }, { "content", systemPrompt } }, { { "role", "user" }, { "content", describeState() } } }) } };
	warming = pending = llm.chat(request);
	if (pending) status = "Calentando el modelo...";
}

// El estado del mundo resumido como texto: es lo único que ve el modelo.
std::string ofApp::describeState() const {
	// Qué provoca el dios AHORA y qué hace realmente cada cosa: el modelo no debe inventarlo.
	static const char * efectos[] = { "lluvia (moja y refresca la tierra)", "sol (calienta y seca la tierra, cielo despejado)",
		"rayos (tormenta: fertilizan el suelo húmedo e incendian el seco)", "viento (dispersa semillas y reseca el suelo)" };
	std::string activos;
	for (int i = 0; i < 4; ++i) {
		if (!events.active[i] && events.level[i] < .15f) continue;
		activos += (activos.empty() ? "" : "; ") + std::string(efectos[i])
			+ (i == 3 ? (events.windDir > 0.f ? " soplando hacia la derecha" : " soplando hacia la izquierda") : "")
			+ (events.active[i] ? "" : " (apagándose)");
	}
	std::string s = "Eventos activos: " + (activos.empty() ? std::string("ninguno, el dios está quieto") : activos) + ".\nTemperamento: ";
	const float total = usage[0] + usage[1] + usage[2] + usage[3];
	if (total < 1.f)
		s += "sin datos todavía";
	else
		s += "lluvia " + pct(usage[0] / total) + ", sol " + pct(usage[1] / total) + ", rayos " + pct(usage[2] / total) + ", viento " + pct(usage[3] / total);
	s += ".\nPaisaje: humedad " + pct(world.avgMoist) + ", calor " + pct(world.heat) + ", inundación " + pct(world.flood)
		+ ", plantas " + ofToString(world.plantsAlive) + ", animales " + ofToString(world.creaturesAlive) + ", vida " + pct(world.life) + ".\n";
	s += "Alerta: " + (world.alert.empty() ? std::string("ninguna") : pretty(world.alert)) + ".\n";
	s += "Cambios desde el mensaje anterior: humedad " + cambio(static_cast<int>(std::round((world.avgMoist - prevMoist) * 100.f)))
		+ "%, calor " + cambio(static_cast<int>(std::round((world.heat - prevHeat) * 100.f)))
		+ "%, plantas " + cambio(world.plantsAlive - prevPlants) + ", animales " + cambio(world.creaturesAlive - prevCreatures) + ".";
	s += "\nCatástrofe permitida: " + (allowedCat.empty() ? std::string("ninguna") : "la naturaleza DEBE enviar una ahora; elige UNA de estas: " + allowedCat) + ".";
	return s;
}

// Qué le falta al mundo -> qué gesto lo corrige. Texto fijo, sin LLM.
std::string ofApp::pickHint() const {
	const std::string lluvia = "extiende los brazos a los lados y llama a la lluvia.";
	const std::string sol = "levanta ambos brazos y despierta al sol.";
	if (world.alert == "incendio") return "Hay fuego: " + lluvia;
	if (world.alert == "inundacion" || world.flood > .1f) return "Hay demasiada agua: " + sol;
	if (world.alert == "sequia") return "La tierra se seca: " + lluvia;
	if (world.avgMoist < .2f) return "La tierra está seca: " + lluvia;
	if (world.avgMoist > .75f) return "La tierra está empapada: " + sol;
	if (world.heat < .2f) return "El paisaje está frío: " + sol;
	if (world.heat > .75f) return "El paisaje arde: " + lluvia;
	if (world.flora < .6f) {
		if (world.avgMoist < .35f) return "La vida necesita más humedad: " + lluvia;
		return "Con la tierra húmeda, lleva las manos al pecho: los rayos fertilizan el suelo.";
	}
	if (world.flora < 1.f) return "Levanta un solo brazo: el viento dispersa las semillas.";
	return "La fauna llega donde hay comida y humedad: alterna lluvia y sol con calma.";
}

// Ejecuta la catástrofe y arma el aviso. false = no se pudo (p. ej. ya no había plantas que quemar).
bool ofApp::triggerCatastrophe(const std::string & kind) {
	auto pick = [](std::initializer_list<const char *> v) { return std::string(*(v.begin() + static_cast<int>(ofRandom(static_cast<float>(v.size()))))); };
	std::string what;
	if (kind == "inundacion") {
		if (!world.triggerFlood()) return false;
		events.natural(Ev::Rain, 12.f); // llueve (y suena) sin que el dios lo pida
		what = pick({ "atrajo una inundación", "desató una inundación" });
	} else if (kind == "incendio") {
		if (!world.triggerFire()) return false;
		what = pick({ "encendió un incendio", "provocó un incendio" });
	} else if (kind == "rayos") {
		if (!world.triggerBolts(5)) return false;
		what = pick({ "desató una tormenta de rayos", "lanzó rayos sobre la tierra" });
	} else if (kind == "tornado") {
		if (!world.triggerTornado()) return false;
		what = pick({ "invocó un tornado", "levantó un tornado" });
	} else
		return false;
	notice = "La naturaleza " + what + ".";
	noticeAt = lastCatastrophe = ofGetElapsedTimef();
	return true;
}

// Cartel genérico encima de la banda del mensaje: lo usan la pista y el aviso de catástrofe.
void ofApp::drawBanner(const std::string & label, const std::string & body, const ofColor & col, float alpha) const {
	if (alpha <= .001f || body.empty()) return;
	const float W = static_cast<float>(ofGetWidth()), H = static_cast<float>(ofGetHeight());
	const auto rows = ofSplitString(wrapPx(text.title, body, W - 160.f, 2), "\n");
	const float lh = 46.f, boxH = 30.f + lh * rows.size() + 14.f;
	const float top = (VH - 160.f) * (H / VH) - boxH;
	ofPushStyle();
	ofSetColor(0, 0, 0, static_cast<int>(130 * alpha));
	ofDrawRectangle(0.f, top, W, boxH);
	ofSetColor(col, static_cast<int>(255 * alpha));
	text.draw(label, (W - text.body.stringWidth(label)) * .5f, top + 22.f);
	for (size_t i = 0; i < rows.size(); ++i) {
		ofPushMatrix();
		ofTranslate((W - text.title.stringWidth(rows[i])) * .5f, top + 30.f + lh * (i + 1) - 8.f);
		text.drawTitle(rows[i]);
		ofPopMatrix();
	}
	ofPopStyle();
}

void ofApp::drawHint() const {
	const float pulse = .85f + .15f * std::sin(static_cast<float>(ofGetElapsedTimef()) * 2.f);
	drawBanner("PISTA DIVINA", hint, ofColor(255, 230, 150), hintAlpha * pulse);
}

void ofApp::drawNotice() const {
	const float age = static_cast<float>(ofGetElapsedTimef() - noticeAt);
	if (notice.empty() || age > 9.f) return;
	const float a = age < .5f ? age / .5f : age > 7.f ? ofMap(age, 7.f, 9.f, 1.f, 0.f, true)
													  : 1.f;
	drawBanner("CATÁSTROFE", notice, ofColor(255, 160, 110), a);
}

void ofApp::response(ofJson & event) {
	pending = false;
	try {
		const auto & data = event.at("body");
		if (event.at("request") == "models") {
			status = "Ollama conectado";
			warmUp();
			return;
		}
		if (warming) { // respuesta del calentamiento: se descarta
			warming = false;
			status.clear();
			return;
		}
		quickRetry = false;
		const auto propuesta = NatureSpec::parse(data.at("message").at("content").get<std::string>());
		ofLogNotice("nature") << "pedida: [" << allowedCat << "] modelo: " << propuesta.catastrofe;
		const bool pedida = !allowedCat.empty();
		if (const char * motivo = rechazo(propuesta.mensaje, events, pedida)) {
			quickRetry = pedida;
			throw std::runtime_error(std::string("Mensaje rechazado: ") + motivo);
		}
		if (pedida && propuesta.catastrofe == "ninguna") {
			quickRetry = true;
			throw std::runtime_error("Se pidio una catastrofe y el modelo respondio ninguna");
		}
		if (propuesta.catastrofe != "ninguna" && allowedCat.find(propuesta.catastrofe) == std::string::npos) {
			quickRetry = pedida; // eligió una no ofrecida: su mensaje narraría algo que no va a ocurrir
			throw std::runtime_error("Catastrofe no permitida: " + propuesta.catastrofe);
		}
		nature = propuesta;
		message = nature.mensaje;
		wrappedW = -1.f; // forzar nuevo corte de líneas
		messageAt = ofGetElapsedTimef();
		messageRed = false;
		if (nature.catastrofe != "ninguna") { // el modelo propone, el código decide
			if (allowedCat.find(nature.catastrofe) != std::string::npos && triggerCatastrophe(nature.catastrofe)) {
				nature.semillas = 0;
				messageRed = true; // el texto narra una catástrofe que sí ocurrió
			} else
				ofLogNotice("nature") << "Catástrofe ignorada: " << nature.catastrofe;
		}
		allowedCat.clear();
		detail.clear();
		rejected = 0;
		status.clear();
		// El modelo propone, el código decide: solo concede semillas si el equilibrio es bueno.
		if (nature.semillas > 0 && world.favorable()) world.grantSeeds(nature.semillas);
	} catch (const std::exception & exc) {
		++rejected;
		quickRetry = !allowedCat.empty(); // cualquier fallo con catástrofe pedida se reintenta pronto
		detail = exc.what();
		status = "Respuesta rechazada; se reintenta (E copia el error)";
		ofLogError("nature") << detail;
	}
}

void ofApp::error(std::string & msg) {
	pending = false;
	warming = false;
	detail = msg;
	status = "No se pudo consultar Ollama (E copia el error)";
	ofLogError("ollama") << msg;
}

void ofApp::draw() {
	ofBackground(0);
	ofPushMatrix();
	ofScale(ofGetWidth() / VW, ofGetHeight() / VH);
	world.draw(debug);
	ofPopMatrix();
	if (!world.won) {
		drawMessage();
		drawHint();
		drawNotice();
	}
	drawBars();
	if (showHud) drawHud();
	if (world.won) drawWin();
}

void ofApp::drawMessage() const {
	const float age = static_cast<float>(ofGetElapsedTimef() - messageAt);
	if (message.empty() || age > 17.f) return;
	const float a = age < .8f ? age / .8f : age > 14.f ? ofMap(age, 14.f, 17.f, 1.f, 0.f, true)
													   : 1.f;
	const float sx = ofGetWidth() / VW, sy = ofGetHeight() / VH;
	ofPushStyle();
	ofSetColor(0, 0, 0, static_cast<int>(120 * a));
	ofDrawRectangle(0.f, (VH - 150.f) * sy, ofGetWidth(), 150.f * sy);
	if (messageRed)
		ofSetColor(255, 70, 60, static_cast<int>(255 * a)); // catástrofe: rojo
	else
		ofSetColor(255, 244, 225, static_cast<int>(255 * a));
	ofPushMatrix();
	ofTranslate(40.f * sx, (VH - 105.f) * sy);
	if (wrappedW != static_cast<float>(ofGetWidth())) { // cortar en líneas es caro (mide palabra por palabra): solo cuando cambia algo
		wrapped = wrapPx(text.title, message, ofGetWidth() - 80.f * sx, 3);
		wrappedW = static_cast<float>(ofGetWidth());
	}
	text.drawTitle(wrapped);
	ofPopMatrix();
	ofPopStyle();
}

// Barras de progreso: siempre visibles (aunque el HUD esté oculto). Al llenar las dos, se gana.
void ofApp::drawBars() const {
	const float sx = ofGetWidth() / VW, sy = ofGetHeight() / VH;
	const float bx = 44.f * sx, by = (120.f + 4 * 14.f + 8.f) * sy; // justo debajo de lluvia / sol / rayos / viento
	ofPushStyle();
	drawStatusBar(text, "flora", world.flora, bx, by, true);
	drawStatusBar(text, "fauna", world.fauna, bx, by + 14.f * sy, true);
	ofPopStyle();
}

void ofApp::drawWin() const {
	const float a = ofClamp(static_cast<float>(ofGetElapsedTimef() - wonAt) / 1.5f, 0.f, 1.f); // fundido de entrada
	const float W = ofGetWidth(), H = ofGetHeight();
	const std::string title = "¡Paisaje completo!", line = "Flora y fauna al 100%: creaste un mundo vivo.", hint = "R para empezar de nuevo";
	ofPushStyle();
	ofSetColor(0, 0, 0, static_cast<int>(150 * a));
	ofDrawRectangle(0.f, 0.f, W, H);
	ofSetColor(255, 244, 225, static_cast<int>(255 * a));
	ofPushMatrix();
	ofTranslate((W - text.title.stringWidth(title)) * .5f, H * .45f);
	text.drawTitle(title);
	ofPopMatrix();
	text.draw(line, (W - text.body.stringWidth(line)) * .5f, H * .45f + 44.f);
	text.draw(hint, (W - text.body.stringWidth(hint)) * .5f, H * .45f + 70.f);
	ofPopStyle();
}

void ofApp::drawHud() const {
	const float sx = ofGetWidth() / VW, sy = ofGetHeight() / VH;
	ofPushStyle();
	ofSetColor(255, 255, 255, 235);
	float y = 26.f * sy;
	const float x = 44.f * sx, line = 16.f * sy;
	const bool testing = pose.forced != PoseId::Absent;
	text.draw("POSE: " + std::string(testing || (pose.streamAlive() && pose.present()) ? poseName(pose.confirmed()) : !pose.streamAlive() ? "Esperando revelación divina"
																																		  : "ausencia estelar"),
		x, y);
	y += line;
	text.draw("humedad " + pct(world.avgMoist) + "  calor " + pct(world.heat) + "  inundación " + pct(world.flood) + "  plantas " + ofToString(world.plantsAlive) + "  fauna " + ofToString(world.creaturesAlive), x, y);
	y += line;
	if (!world.alert.empty()) {
		ofSetColor(255, 150, 90);
		text.draw("ALERTA: " + pretty(world.alert), x, y);
		y += line;
		ofSetColor(255, 255, 255, 235);
	}
	text.draw(status, x, y);
	y += line;
	// diagnóstico de la conexión con Python: debería rondar 20-30 mensajes/s
	const float r = pose.rate();
	ofSetColor(r < 10.f ? ofColor(255, 120, 100) : ofColor(160, 255, 170), 220);
	text.drawSmall("OSC: " + ofToString(r, 0) + " msg/s  |  " + ofToString(ofGetFrameRate(), 0) + " fps", x, y);
	ofSetColor(255, 255, 255, 235);
	// anillo: cuánto falta para confirmar una pose nueva
	const float h = pose.holdProgress();
	if (h > 0.f) {
		ofPolyline ring;
		for (int i = 0; i <= 40; ++i) {
			const float a = -HALF_PI + TWO_PI * h * i / 40.f;
			ring.addVertex(24.f * sx + std::cos(a) * 10.f, 24.f * sy + std::sin(a) * 10.f);
		}
		ofSetLineWidth(3.f);
		ofSetColor(255, 230, 120);
		ring.draw();
	}
	// barras de eventos: lluvia, sol, rayos, viento
	static const char * names4[] = { "lluvia", "sol", "rayos", "viento" };
	for (int i = 0; i < 4; ++i)
		drawStatusBar(text, names4[i], events.level[i], 44.f * sx, (120.f + i * 14.f) * sy);
	ofPopStyle();
}

void ofApp::keyPressed(int key) {
	static const PoseId testPoses[] = { PoseId::ArmsSide, PoseId::ArmsUp, PoseId::ArmsTorso, PoseId::WindLeft, PoseId::WindRight };
	if (key >= '1' && key <= '5') {
		pose.forced = testPoses[key - '1'];
		return;
	}
	switch (key >= 0 && key < 128 ? std::tolower(key) : key) {
	case '0':
		pose.forced = PoseId::Absent;
		break;
	case 'd':
		debug = !debug;
		break;
	case 'h':
		showHud = !showHud;
		break;
	case 'f':
		ofToggleFullscreen();
		break;
	case 'r': {
		const auto md = events.minDuration;
		events = NatureEvents();
		events.minDuration = md;
		usage.fill(0.f);
		world.reset();
		sound.reset();
		message.clear();
		messageRed = false;
		wrappedW = -1.f;
		notice.clear();
		allowedCat.clear();
		quickRetry = false;
		rejected = 0;
		lastCatastrophe = ofGetElapsedTimef();
		hintAlpha = 0;
		neutralSince = -1;
		break;
	}
	case '7':
		triggerCatastrophe("inundacion");
		break;
	case '8':
		triggerCatastrophe("incendio");
		break;
	case '9':
		triggerCatastrophe("rayos");
		break;
	case 't':
		triggerCatastrophe("tornado");
		break; // necesita 3 o más animales vivos
	case 'l':
		connect();
		break;
	case 'e':
		ofSetClipboardString(status + "\n" + detail);
		break;
	case '6':
		pose.forced = PoseId::Neutral;
		break;
	case 'm': { // pasa la ventana al siguiente monitor y la pone a pantalla completa
		int cantidad = 0;
		GLFWmonitor ** monitores = glfwGetMonitors(&cantidad);
		if (cantidad < 2) break;
		monitorDestino = (monitorDestino + 1) % cantidad;
		int mx = 0, my = 0;
		glfwGetMonitorPos(monitores[monitorDestino], &mx, &my);
		ofSetFullscreen(false);
		ofSetWindowShape(1280, 720);
		ofSetWindowPosition(mx + 100, my + 100);
		esperaMonitor = 5; // unos cuadros para que la ventana llegue al otro monitor
		break;
	}
	}
}

void ofApp::exit() {
	sound.stopAll();
	if (initialized) {
		ofRemoveListener(llm.response, this, &ofApp::response);
		ofRemoveListener(llm.error, this, &ofApp::error);
		llm.close();
	}
}