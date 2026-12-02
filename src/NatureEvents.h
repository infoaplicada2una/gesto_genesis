#pragma once
#include "PoseInput.h"
#include <array>

// EVENTOS NATURALES: pose confirmada -> evento con intensidad suave (0..1).
// Duración mínima: una vez disparado, el evento sigue activo minDuration segundos aunque
// el cuerpo cambie de pose. Mientras la pose se mantenga, el evento continúa.
// Los eventos pueden solaparse (p. ej. la lluvia se va apagando cuando ya sale el sol).
// Además la NATURALEZA puede provocar un evento por su cuenta (natural()): sube y baja con
// el mismo attack/release y se suma al del dios con max(), así el mundo y el sonido lo siguen.
enum class Ev { Rain, Sun, Bolt, Wind, Count };

struct NatureEvents {
    std::array<float,4> minDuration{8.f,8.f,6.f,8.f}; // lluvia, sol, rayos, viento (s)
    float attack=1.5f,release=2.5f;                   // segundos para subir / bajar la intensidad
    std::array<float,4> level{};
    std::array<bool,4> active{};
    std::array<double,4> since{};
    std::array<float,4> nature{};     // intensidad provocada por la naturaleza (no por el dios)
    std::array<float,4> natureLeft{}; // segundos que le quedan
    float windDir=1.f; // +1: el viento sopla hacia la derecha de la pantalla

    // Mapeo pose -> evento. Para agregar uno: sumar una pose en PoseInput.h y un caso acá.
    static int eventOf(PoseId p) {
        switch (p) {
            case PoseId::ArmsSide: return static_cast<int>(Ev::Rain);
            case PoseId::ArmsUp:    return static_cast<int>(Ev::Sun);  // ambas muñecas por encima de la nariz
            case PoseId::ArmsTorso: return static_cast<int>(Ev::Bolt); // ambas muñecas dentro del torso
            case PoseId::WindLeft:
            case PoseId::WindRight: return static_cast<int>(Ev::Wind);
            default: return -1;
        }
    }

    // La naturaleza provoca un evento durante 'seconds' segundos.
    void natural(Ev e,float seconds) {
        float& left=natureLeft[static_cast<int>(e)];
        left=std::max(left,seconds);
    }

    void update(PoseId pose,double now,float dt) {
        const int wanted=eventOf(pose);
        if (pose==PoseId::WindLeft) windDir=1.f;        // brazo izquierdo arriba: sopla hacia la derecha
        else if (pose==PoseId::WindRight) windDir=-1.f;
        for (int i=0;i<4;++i) {
            if (i==wanted) { if (!active[i]) { active[i]=true; since[i]=now; } }
            else if (active[i] && now-since[i]>=minDuration[i]) active[i]=false;
            const float step=dt/(active[i] ? attack : release);
            level[i]+=ofClamp((active[i] ? 1.f : 0.f)-level[i],-step,step);
            natureLeft[i]=std::max(0.f,natureLeft[i]-dt);
            const float target=natureLeft[i]>0.f ? 1.f : 0.f;
            const float ns=dt/(target>nature[i] ? attack : release);
            nature[i]+=ofClamp(target-nature[i],-ns,ns);
        }
    }
    float operator()(Ev e) const { const int i=static_cast<int>(e); return std::max(level[i],nature[i]); }
};