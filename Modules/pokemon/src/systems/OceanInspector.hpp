#pragma once

#include "OceanStyle.hpp"
#include <Frigga/Module/FriComponentInspector.hpp>

namespace ocean
{
    inline void DrawOceanStyle(OceanStyle &s, fg::FriComponentInspector &ui)
    {
        ui.Checkbox("Ativo", s.enabled);
        ui.Checkbox("Renderizar no modo de Edicao", s.renderInEditor);
        ui.TextDisabled("Nivel do mar: Transform Y");
        ui.BeginDisabled(!s.enabled);
        auto rgb = [&](const char *label, fra::Vec3 &v) {
            ui.DragFloat3(label, v, .005f);
            v.x = std::max(0.f, v.x);
            v.y = std::max(0.f, v.y);
            v.z = std::max(0.f, v.z);
        };

        ui.TextDisabled("Agua e costa / RGB linear");
        rgb("Agua profunda", s.water);
        rgb("Agua rasa", s.shallowColor);
        ui.DragFloat("Profundidade rasa", s.shallowDepth, .1f, .51f, 100.f);
        ui.DragFloat("Opacidade", s.opacity, .005f, 0.f, 5.f);
        rgb("Espuma", s.foamColor);
        ui.DragFloat("Faixa de espuma", s.foamWidth, .01f, .04f, 5.f);
        ui.DragFloat("Intensidade da espuma", s.foamStrength, .01f, 0.f, 3.f);
        rgb("Cristas", s.crest);
        ui.DragFloat("Brilho das cristas", s.crestGlow, .01f, 0.f, 5.f);

        ui.TextDisabled("Ondas");
        ui.DragFloat("Amplitude", s.waveHeight, .005f, 0.f, 5.f);
        ui.DragFloat("Comprimento", s.swellLength, .2f, .5f, 300.f);
        ui.DragFloat("Velocidade", s.speed, .01f, 0.f, 5.f);
        ui.DragFloat("Direcao (graus)", s.direction, .5f, -180.f, 180.f);
        ui.DragFloat("Dispersao", s.spread, .01f, 0.f, 1.f);
        ui.DragFloat("Picos", s.sharpness, .01f, .1f, 5.f);
        ui.DragFloat("Arrasto", s.drag, .01f, 0.f, 1.f);
        ui.DragFloat("Atenuacao", s.falloff, .01f, 0.f, 1.f);
        ui.DragFloat("Razao de frequencia", s.lengthRatio, .01f, 1.f, 2.f);
        ui.SliderInt("Camadas de ondas", s.waveCount, 1, 12);

        ui.TextDisabled("Ondulacoes finas");
        ui.DragFloat("Intensidade fina", s.chopStrength, .005f, 0.f, 1.f);
        ui.DragFloat("Escala fina", s.chopSize, .05f, .05f, 30.f);
        ui.DragFloat("Atenuacao fina", s.chopFalloff, .01f, 0.f, 1.f);
        ui.DragFloat("Velocidade fina", s.chopSpeed, .01f, 0.f, 5.f);
        ui.SliderInt("Camadas finas", s.chopOctaves, 1, 12);

        ui.TextDisabled("Reflexos e atmosfera");
        ui.DragFloat("Reflexividade", s.reflectivity, .01f, 0.f, 1.f);
        ui.DragFloat("Rugosidade", s.roughness, .0001f, .0001f, .2f);
        ui.DragFloat("Azimute solar", s.sunAzimuth, .5f, -180.f, 180.f);
        ui.DragFloat("Elevacao solar", s.sunElevation, .5f, 0.f, 90.f);
        rgb("Reflexo solar", s.glintColor);
        ui.DragFloat("Brilho solar", s.glint, .05f, 0.f, 20.f);
        rgb("Ceu", s.zenith);
        rgb("Horizonte", s.horizon);
        ui.DragFloat("Inicio da neblina", s.hazeStart, 5.f, 0.f, 9999.f);
        ui.DragFloat("Fim da neblina", s.hazeEnd, 5.f, s.hazeStart + 1.f, 10000.f);
        ui.DragFloat("Curva da neblina", s.hazeCurve, .01f, .01f, 5.f);
        ui.DragFloat("Curvatura", s.roundness, .005f, 0.f, 1.f);

        ui.TextDisabled("Debaixo da agua");
        rgb("Cor submersa", s.underwater);
        rgb("Absorcao por metro", s.absorption);
        ui.EndDisabled();
    }
}
