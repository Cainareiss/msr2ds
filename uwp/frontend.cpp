// SPDX-License-Identifier: GPL-3.0-or-later
#include "frontend.h"
#include <algorithm>
#include <array>
#include <limits>
#include <stdexcept>
#include <string_view>

namespace msr::uwp {
namespace {
using Color = std::array<std::uint8_t, 3>;
constexpr Color ink{232,241,248}, muted{139,163,181}, teal{74,224,196};
constexpr Color amber{255,190,94}, panel{17,31,45}, border{36,55,70};

// Simple geometric 5x7 capitals, authored here to avoid font dependencies.
std::array<unsigned char,7> glyph(char ch) {
    switch (ch) {
    case 'A': return {14,17,17,31,17,17,17};
    case 'B': return {30,17,17,30,17,17,30};
    case 'C': return {14,17,16,16,16,17,14};
    case 'D': return {30,17,17,17,17,17,30};
    case 'E': return {31,16,16,30,16,16,31};
    case 'F': return {31,16,16,30,16,16,16};
    case 'G': return {14,17,16,23,17,17,15};
    case 'H': return {17,17,17,31,17,17,17};
    case 'I': return {31,4,4,4,4,4,31};
    case 'J': return {7,2,2,2,18,18,12};
    case 'K': return {17,18,20,24,20,18,17};
    case 'L': return {16,16,16,16,16,16,31};
    case 'M': return {17,27,21,21,17,17,17};
    case 'N': return {17,25,25,21,19,19,17};
    case 'O': return {14,17,17,17,17,17,14};
    case 'P': return {30,17,17,30,16,16,16};
    case 'Q': return {14,17,17,17,21,18,13};
    case 'R': return {30,17,17,30,20,18,17};
    case 'S': return {15,16,16,14,1,1,30};
    case 'T': return {31,4,4,4,4,4,4};
    case 'U': return {17,17,17,17,17,17,14};
    case 'V': return {17,17,17,17,17,10,4};
    case 'W': return {17,17,17,21,21,27,17};
    case 'X': return {17,17,10,4,10,17,17};
    case 'Y': return {17,17,10,4,4,4,4};
    case 'Z': return {31,1,2,4,8,16,31};
    case '0': return {14,17,19,21,25,17,14};
    case '1': return {4,12,4,4,4,4,14};
    case '2': return {14,17,1,2,4,8,31};
    case '3': return {30,1,1,14,1,1,30};
    case '4': return {2,6,10,18,31,2,2};
    case '5': return {31,16,16,30,1,1,30};
    case '6': return {14,16,16,30,17,17,14};
    case '7': return {31,1,2,4,8,8,8};
    case '8': return {14,17,17,14,17,17,14};
    case '9': return {14,17,17,15,1,1,14};
    case '/': return {1,2,2,4,8,8,16};
    case '-': return {0,0,0,31,0,0,0};
    case '.': return {0,0,0,0,0,6,6};
    case ':': return {0,6,6,0,6,6,0};
    case '+': return {0,4,4,31,4,4,0};
    default: return {};
    }
}

class Canvas {
    unsigned w, h;
    std::vector<std::uint8_t>& out;
    double scale, ox, oy;
public:
    Canvas(unsigned width, unsigned height, std::vector<std::uint8_t>& pixels)
        : w(width), h(height), out(pixels),
          scale(std::min(width / 1280.0, height / 720.0)),
          ox((width - 1280 * scale) / 2), oy((height - 720 * scale) / 2) {}
    void rect(int x, int y, int rw, int rh, Color c) {
        auto x0 = std::clamp(int(ox + x * scale), 0, int(w));
        auto y0 = std::clamp(int(oy + y * scale), 0, int(h));
        auto x1 = std::clamp(int(ox + (x + rw) * scale), 0, int(w));
        auto y1 = std::clamp(int(oy + (y + rh) * scale), 0, int(h));
        for (int py=y0; py<y1; ++py) for (int px=x0; px<x1; ++px) {
            auto* p = out.data() + (std::size_t(py) * w + px) * 4;
            p[0]=c[2]; p[1]=c[1]; p[2]=c[0]; p[3]=255;
        }
    }
    void text(int x, int y, int size, std::string_view value, Color c) {
        for (const auto ch : value) {
            const auto bits = glyph(ch);
            for (int row=0; row<7; ++row) for (int col=0; col<5; ++col)
                if (bits[row] & (1 << (4-col)))
                    rect(x+col*size, y+row*size, size, size, c);
            x += 6*size;
        }
    }
    void card(int x, int y, int rw, int rh) {
        rect(x,y,rw,rh,border); rect(x+1,y+1,rw-2,rh-2,panel);
    }
};
}

void render_frontend(unsigned width, unsigned height,
                     std::vector<std::uint8_t>& pixels,
                     const FrontendState& state) {
    if (!width || !height) { pixels.clear(); return; }
    // Bound both the allocation and Canvas's integer coordinate conversions.
    if (width > 16384 || height > 16384 ||
        std::size_t(width) > std::numeric_limits<std::size_t>::max() / height / 4)
        throw std::length_error("frontend dimensions exceed supported bounds");
    pixels.resize(std::size_t(width)*height*4);
    for (unsigned y=0; y<height; ++y) for (unsigned x=0; x<width; ++x) {
        auto* p = pixels.data()+(std::size_t(y)*width+x)*4;
        p[0]=std::uint8_t(29+13*y/height); p[1]=std::uint8_t(18+8*y/height);
        p[2]=std::uint8_t(10+4*y/height); p[3]=255;
    }
    Canvas c(width,height,pixels);
    c.rect(64,60,5,44,teal);
    c.text(86,63,5,"MSR / XBOX",ink);
    c.text(955,70,2,"DARKREIS / PORT UWP",muted);
    c.rect(64,130,1152,1,border);
    c.text(66,170,2,"PREVIEW DE PLATAFORMA",teal);
    c.text(64,211,5,"UM NOVO DESTINO.",ink);
    c.text(66,266,2,"INTEGRACAO DO RUNTIME EM DESENVOLVIMENTO",muted);

    c.card(64,326,742,242);
    c.rect(65,327,4,240,amber);
    c.text(92,355,2,"ESTADO DO JOGO",muted);
    const char* title = "RUNTIME PENDENTE";
    const char* line1 = "O MOTOR AINDA NAO ESTA INCLUIDO NESTA BUILD.";
    const char* line2 = "A TELA DO JOGO APARECERA APOS A INTEGRACAO.";
    if (state.runtime_linked) {
        if (state.runtime_status < 0) {
            title="FALHA AO INICIAR";
            line1="O RUNTIME ENCERROU COM ERRO.";
            line2="CONSULTE OS LOGS NA PASTA LOCAL DO APP.";
        } else if (state.runtime_status == 2) {
            title="SESSAO ENCERRADA";
            line1="O RUNTIME FINALIZOU A EXECUCAO.";
            line2="REABRA O APP PARA INICIAR OUTRA SESSAO.";
        } else {
            title="AGUARDANDO IMAGEM";
            line1="O RUNTIME AINDA NAO ENVIOU UM FRAME VALIDO.";
            line2="A INICIALIZACAO DO JOGO NAO FOI CONFIRMADA.";
        }
    }
    c.text(92,397,4,title,amber);
    c.text(92,460,2,line1,ink);
    c.text(92,490,2,line2,muted);
    c.text(92,533,1,"NENHUM DADO DO JOGO INCLUIDO",muted);

    c.card(830,326,386,112);
    c.text(854,350,2,"APRESENTACAO",muted);
    c.text(854,385,3,"DIRECTX 12",teal);
    c.card(830,454,386,114);
    c.text(854,477,2,"CONTROLE",muted);
    c.text(854,514,2,state.gamepad_connected ? "CONECTADO" : "NAO CONECTADO",
           state.gamepad_connected ? teal : muted);
    if (state.buttons) c.rect(1170,514,16,16,teal);

    c.rect(64,626,1152,1,border);
    c.text(66,651,2,"MSR2DS / UWP X64",muted);
    c.text(810,651,2,"BUILD DE DESENVOLVIMENTO",muted);
}
}
