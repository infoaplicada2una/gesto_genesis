#pragma once
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <map>
#include <nlohmann/json.hpp>
#include <stdexcept>
#include <string>

//   mensaje    narración poética de las consecuencias de las acciones del dios (se muestra en pantalla)
//   semillas   0..3: cuántas semillas ocultas despiertan (OF solo las concede si el equilibrio es bueno)
//   catastrofe ninguna | inundacion | incendio | rayos | tornado (OF solo la aplica si se la ofreció al modelo)
struct NatureSpec {
	std::string mensaje;
	int semillas = 0;
	std::string catastrofe = "ninguna";

	static std::string normalizeToken(std::string s) { // minúsculas y sin la ó de "inundación"
		for (auto & c : s)
			if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
		for (size_t p; (p = s.find("\xC3\xB3")) != std::string::npos;)
			s.replace(p, 2, "o");
		return s;
	}
	static bool validCatastrofe(const std::string & s) {
		return s == "ninguna" || s == "inundacion" || s == "incendio" || s == "rayos" || s == "tornado";
	}
	// Solo letras latinas y puntuación general: el modelo a veces se "escapa" a chino, cirílico o emojis,
	// y la fuente cargada (Latin-1 + Latin-A + puntuación) no los puede dibujar.
	static bool latinOnly(const std::string & s) {
		for (size_t i = 0; i < s.size();) {
			const unsigned char c = s[i];
			uint32_t cp;
			size_t n;
			if (c < 0x80) {
				cp = c;
				n = 1;
			} else if ((c & 0xE0) == 0xC0) {
				cp = c & 0x1F;
				n = 2;
			} else if ((c & 0xF0) == 0xE0) {
				cp = c & 0x0F;
				n = 3;
			} else if ((c & 0xF8) == 0xF0) {
				cp = c & 0x07;
				n = 4;
			} else
				return false;
			if (i + n > s.size()) return false;
			for (size_t k = 1; k < n; ++k)
				cp = (cp << 6) | (static_cast<unsigned char>(s[i + k]) & 0x3F);
			if (!(cp < 0x250 || (cp >= 0x2000 && cp <= 0x206F))) return false;
			i += n;
		}
		return true;
	}
	// Corrector liviano: un modelo de 1.5B a veces omite tildes y eñes. Esta tabla repara las palabras
	// más probables del vocabulario de la obra. Para sumar palabras, agregarlas a la tabla.
	static std::string fixSpelling(const std::string & s) {
		static const std::map<std::string, std::string> table = {
			{ "inundacion", "inundación" }, { "inundaciones", "inundaciones" }, { "sequia", "sequía" }, { "arido", "árido" }, { "aridos", "áridos" },
			{ "arida", "árida" }, { "aridas", "áridas" }, { "desertico", "desértico" }, { "montana", "montaña" }, { "montanas", "montañas" },
			{ "sueno", "sueño" }, { "suenos", "sueños" }, { "pequeno", "pequeño" }, { "pequena", "pequeña" }, { "tambien", "también" },
			{ "ademas", "además" }, { "aqui", "aquí" }, { "alli", "allí" }, { "asi", "así" }, { "despues", "después" }, { "dia", "día" },
			{ "dias", "días" }, { "creacion", "creación" }, { "destruccion", "destrucción" }, { "energia", "energía" }, { "fertil", "fértil" },
			{ "habitat", "hábitat" }, { "mas", "más" }, { "arbol", "árbol" }, { "arboles", "árboles" }, { "rapido", "rápido" },
			{ "corazon", "corazón" }, { "despertara", "despertará" }, { "crecera", "crecerá" }, { "creceran", "crecerán" },
			{ "brotara", "brotará" }, { "brotaran", "brotarán" }, { "sera", "será" }, { "seran", "serán" }, { "ultimo", "último" },
			{ "unico", "único" }, { "germinacion", "germinación" }, { "vision", "visión" }, { "tormenta", "tormenta" }
		};
		std::string out, tok;
		auto flush = [&]() {
			if (tok.empty()) return;
			std::string low = tok;
			for (auto & c : low)
				if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
			const auto it = table.find(low);
			if (it == table.end())
				out += tok;
			else {
				std::string r = it->second;
				if (tok[0] >= 'A' && tok[0] <= 'Z') r[0] = static_cast<char>(r[0] - 32);
				out += r;
			}
			tok.clear();
		};
		for (unsigned char c : s) {
			if (std::isalpha(c) || c >= 0x80)
				tok += static_cast<char>(c);
			else {
				flush();
				out += static_cast<char>(c);
			}
		}
		flush();
		return out;
	}
	// Limpieza final de una frase: espacios, mayúscula inicial y punto final.
	static std::string polish(std::string s) {
		std::string t;
		bool space = false;
		for (unsigned char c : s) {
			if (c == ' ') {
				space = true;
				continue;
			}
			if (space && !t.empty()) t += ' ';
			space = false;
			t += static_cast<char>(c);
		}
		t = fixSpelling(t);
		if (t.empty()) return t;
		if (t[0] >= 'a' && t[0] <= 'z') t[0] = static_cast<char>(t[0] - 32);
		const bool ended = t.back() == '.' || t.back() == '!' || t.back() == '?' || (t.size() >= 3 && t.compare(t.size() - 3, 3, "\xE2\x80\xA6") == 0);
		if (!ended) t += '.';
		return t;
	}
	static NatureSpec parse(const std::string & raw) {
		if (raw.size() > 2048) throw std::runtime_error("Respuesta demasiado larga");
		const auto json = nlohmann::json::parse(raw);
		if (!json.is_object() || json.size() < 2 || json.size() > 3) throw std::runtime_error("Se necesitan 2 o 3 campos");
		if (json.size() == 3 && !json.contains("catastrofe")) throw std::runtime_error("Campo inesperado");
		NatureSpec v;
		v.mensaje = json.at("mensaje").get<std::string>();
		if (!json.at("semillas").is_number()) throw std::runtime_error("semillas debe ser un numero");
		v.semillas = json.at("semillas").get<int>();
		if (json.contains("catastrofe")) { // opcional: si el modelo la omite, es "ninguna"
			if (!json.at("catastrofe").is_string()) throw std::runtime_error("catastrofe debe ser texto");
			v.catastrofe = normalizeToken(json.at("catastrofe").get<std::string>());
			if (!validCatastrofe(v.catastrofe)) throw std::runtime_error("Catastrofe desconocida");
		}
		if (!latinOnly(v.mensaje)) throw std::runtime_error("Caracteres no latinos en la respuesta");
		v.mensaje = polish(v.mensaje);
		const auto length = std::count_if(v.mensaje.begin(), v.mensaje.end(), [](unsigned char c) { return (c & 0xc0) != 0x80; });
		if (length < 1 || length > 160 || v.mensaje.find_first_of("\r\n\t") != std::string::npos)
			throw std::runtime_error("Mensaje: 1-160 caracteres en una linea");
		if (v.semillas < 0 || v.semillas > 3) throw std::runtime_error("Semillas fuera de 0-3");
		return v;
	}
};