// SPDX-License-Identifier: GPL-3.0-or-later
#include "frontend.h"
#include "frontend_font.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <string_view>

namespace msr::uwp {
namespace {
using Color = std::array<std::uint8_t, 3>;
constexpr Color ink{241,244,234}, muted{146,168,166}, teal{103,229,206};
constexpr Color amber{255,172,72}, dark{6,15,20}, line{66,94,94};
constexpr unsigned max_image_dimension = 8192;

struct Font {
    const font_data::Glyph* glyphs;
    std::array<std::vector<std::uint8_t>, sizeof(font_data::characters)-1> masks;
    Font(const font_data::Glyph* table, const std::uint8_t* runs) : glyphs(table) {
        for (std::size_t n=0; n<masks.size(); ++n) {
            const auto& g = table[n];
            masks[n].reserve(std::size_t(g.w)*g.h);
            for (unsigned i=0; i<g.bytes; i+=2)
                masks[n].insert(masks[n].end(), runs[g.offset+i], runs[g.offset+i+1]);
        }
    }
};
const Font& font(bool title) {
    static const Font body(font_data::body_glyphs, font_data::body_runs);
    static const Font heading(font_data::title_glyphs, font_data::title_runs);
    return title ? heading : body;
}

class Canvas {
    unsigned w, h;
    std::vector<std::uint8_t>& out;
    float scale, ox, oy;
    void blend(int x, int y, Color color, float alpha) {
        auto* p = out.data() + (std::size_t(y)*w+x)*4;
        alpha = std::clamp(alpha,0.0f,1.0f);
        for (unsigned c=0; c<3; ++c)
            p[c] = std::uint8_t(p[c]*(1-alpha)+color[2-c]*alpha+0.5f);
    }
public:
    Canvas(unsigned width, unsigned height, std::vector<std::uint8_t>& pixels)
        : w(width), h(height), out(pixels),
          scale(std::min(width/1280.0f,height/720.0f)),
          ox((width-1280*scale)/2), oy((height-720*scale)/2) {}
    void rect(float x, float y, float rw, float rh, Color color, float alpha=1) {
        const float l=ox+x*scale, t=oy+y*scale, r=l+rw*scale, b=t+rh*scale;
        const int x0=std::clamp(int(std::floor(l)),0,int(w));
        const int y0=std::clamp(int(std::floor(t)),0,int(h));
        const int x1=std::clamp(int(std::ceil(r)),0,int(w));
        const int y1=std::clamp(int(std::ceil(b)),0,int(h));
        for (int py=y0; py<y1; ++py) for (int px=x0; px<x1; ++px) {
            const float coverage = std::max(0.0f,std::min(r,float(px+1))-std::max(l,float(px))) *
                                   std::max(0.0f,std::min(b,float(py+1))-std::max(t,float(py)));
            blend(px,py,color,alpha*coverage);
        }
    }
    void text(float x, float baseline, float em, std::string_view value,
              Color color, bool title=false, float tracking=0) {
        const auto& f=font(title);
        const float zoom=em/font_data::em, pixel_zoom=zoom*scale;
        for (char ch : value) {
            const auto n=std::string_view(font_data::characters).find(ch);
            if (n==std::string_view::npos) { x+=em*0.5f; continue; }
            const auto& g=f.glyphs[n];
            const auto& mask=f.masks[n];
            const float left=ox+(x+g.x*zoom)*scale, top=oy+(baseline+g.y*zoom)*scale;
            const int x0=std::clamp(int(std::floor(left)),0,int(w));
            const int y0=std::clamp(int(std::floor(top)),0,int(h));
            const int x1=std::clamp(int(std::ceil(left+g.w*pixel_zoom)),0,int(w));
            const int y1=std::clamp(int(std::ceil(top+g.h*pixel_zoom)),0,int(h));
            for (int py=y0;py<y1;++py) for (int px=x0;px<x1;++px) {
                const float sx=(px+0.5f-left)/pixel_zoom-0.5f;
                const float sy=(py+0.5f-top)/pixel_zoom-0.5f;
                const int ix=int(std::floor(sx)), iy=int(std::floor(sy));
                const float fx=sx-ix, fy=sy-iy;
                auto sample=[&](int xx,int yy) {
                    if(xx<0 || yy<0 || xx>=int(g.w) || yy>=int(g.h)) return 0.0f;
                    return float(mask[std::size_t(yy)*g.w+xx]);
                };
                const float a=(sample(ix,iy)*(1-fx)+sample(ix+1,iy)*fx)*(1-fy)+
                              (sample(ix,iy+1)*(1-fx)+sample(ix+1,iy+1)*fx)*fy;
                blend(px,py,color,a/255.0f);
            }
            x+=g.advance*zoom+tracking;
        }
    }
    void corners(float x,float y,float rw,float rh,Color color) {
        constexpr float length=14;
        rect(x,y,length,1,color); rect(x,y,1,length,color);
        rect(x+rw-length,y,length,1,color); rect(x+rw-1,y,1,length,color);
        rect(x,y+rh-1,length,1,color); rect(x,y+rh-length,1,length,color);
        rect(x+rw-length,y+rh-1,length,1,color); rect(x+rw-1,y+rh-length,1,length,color);
    }
};

std::uint32_t le32(const std::uint8_t* p) {
    return std::uint32_t(p[0]) | (std::uint32_t(p[1])<<8) |
           (std::uint32_t(p[2])<<16) | (std::uint32_t(p[3])<<24);
}
}

FrontendBackdrop load_frontend_bmp(std::istream& source) {
    std::array<std::uint8_t,54> h{};
    if (!source.read(reinterpret_cast<char*>(h.data()),h.size()) || h[0]!='B' || h[1]!='M')
        throw std::runtime_error("invalid BMP header");
    const auto offset=le32(h.data()+10), dib=le32(h.data()+14);
    const auto w=le32(h.data()+18), raw_h=le32(h.data()+22);
    const bool top_down=(raw_h&0x80000000u)!=0;
    const auto height=top_down ? (~raw_h+1u) : raw_h;
    const unsigned bits=unsigned(h[28])|(unsigned(h[29])<<8);
    if (dib<40 || offset<54 || std::uint64_t(offset)<14ull+dib ||
        !w || w>max_image_dimension || !height || height>max_image_dimension ||
        h[26]!=1 || h[27]!=0 || (bits!=24 && bits!=32) || le32(h.data()+30)!=0)
        throw std::runtime_error("unsupported BMP dimensions or pixel format");
    source.seekg(offset,std::ios::beg);
    if (!source) throw std::runtime_error("invalid BMP pixel offset");
    FrontendBackdrop image{w,height,{}};
    image.bgra.resize(std::size_t(w)*height*4);
    const std::size_t stride=(std::size_t(w)*(bits/8)+3)&~std::size_t(3);
    std::vector<std::uint8_t> row(stride);
    for (unsigned y=0;y<height;++y) {
        if (!source.read(reinterpret_cast<char*>(row.data()),row.size()))
            throw std::runtime_error("truncated BMP pixels");
        auto* dest=image.bgra.data()+std::size_t(top_down ? y : height-1-y)*w*4;
        for(unsigned x=0;x<w;++x) {
            const auto* pixel=row.data()+std::size_t(x)*(bits/8);
            dest[x*4]=pixel[0]; dest[x*4+1]=pixel[1]; dest[x*4+2]=pixel[2];
            dest[x*4+3]=255; // BI_RGB's fourth byte is reserved, not alpha.
        }
    }
    return image;
}

void render_frontend(unsigned width,unsigned height,std::vector<std::uint8_t>& pixels,
                     const FrontendState& state,const FrontendBackdrop* backdrop) {
    if (!width || !height) { pixels.clear(); return; }
    if(width>16384 || height>16384 ||
       std::size_t(width)>std::numeric_limits<std::size_t>::max()/height/4)
        throw std::length_error("frontend dimensions exceed supported bounds");
    pixels.resize(std::size_t(width)*height*4);
    const bool image=backdrop && backdrop->width && backdrop->height &&
        backdrop->width<=max_image_dimension && backdrop->height<=max_image_dimension &&
        backdrop->bgra.size()==std::size_t(backdrop->width)*backdrop->height*4;
    const float cover=image ? std::max(float(width)/backdrop->width,float(height)/backdrop->height) : 1;
    const float crop_x=image ? (backdrop->width*cover-width)*0.75f : 0;
    const float crop_y=image ? (backdrop->height*cover-height)*0.32f : 0;
    for(unsigned y=0;y<height;++y) for(unsigned x=0;x<width;++x) {
        auto* p=pixels.data()+(std::size_t(y)*width+x)*4;
        const float nx=float(x)/width, ny=float(y)/height;
        p[0]=std::uint8_t(22+20*nx); p[1]=std::uint8_t(15+14*nx); p[2]=9; p[3]=255;
        if(image) {
            const float sx=std::clamp((x+crop_x+0.5f)/cover-0.5f,0.0f,float(backdrop->width-1));
            const float sy=std::clamp((y+crop_y+0.5f)/cover-0.5f,0.0f,float(backdrop->height-1));
            const unsigned ix=unsigned(sx), iy=unsigned(sy);
            const unsigned jx=std::min(ix+1,backdrop->width-1), jy=std::min(iy+1,backdrop->height-1);
            const float fx=sx-ix,fy=sy-iy;
            auto sample=[&](unsigned xx,unsigned yy,unsigned c) {
                return float(backdrop->bgra[(std::size_t(yy)*backdrop->width+xx)*4+c]);
            };
            const float alpha=sample(ix,iy,3)/255.0f;
            for(unsigned c=0;c<3;++c) {
                const float value=(sample(ix,iy,c)*(1-fx)+sample(jx,iy,c)*fx)*(1-fy)+
                                  (sample(ix,jy,c)*(1-fx)+sample(jx,jy,c)*fx)*fy;
                p[c]=std::uint8_t(value*alpha+p[c]*(1-alpha));
            }
        }
        // Directional scrims preserve the artwork and keep every status readable.
        const float left=0.90f*std::pow(std::max(0.0f,1-nx/0.82f),1.45f);
        const float bottom=0.72f*std::clamp((ny-0.66f)/0.34f,0.0f,1.0f);
        const float top=0.30f*std::clamp((0.16f-ny)/0.16f,0.0f,1.0f);
        const float shade=1-(1-left)*(1-bottom)*(1-top);
        for(unsigned c=0;c<3;++c) p[c]=std::uint8_t(p[c]*(1-shade)+dark[2-c]*shade);
    }
    Canvas c(width,height,pixels);
    c.rect(48,42,4,24,amber);
    c.text(64,53,11,"SR388 / MISSION LOG",ink,false,2.1f);
    c.text(64,69,9,"DARKREIS / XBOX PORT",muted,false,1.4f);
    c.text(1090,53,10,"UWP / X64",muted,false,1.8f);
    c.rect(48,96,1184,1,line,0.45f);

    c.text(52,169,17,"METROID",amber,false,6);
    c.text(44,246,80,"SAMUS",ink,true,1);
    c.text(43,326,80,"RETURNS",ink,true,0.3f);
    c.rect(48,351,46,3,amber);
    c.rect(101,352,270,1,line,0.7f);
    c.text(49,380,12,"UMA NOVA FRONTEIRA NO XBOX",muted,false,1.6f);

    c.rect(48,436,514,140,dark,0.84f);
    c.rect(48,436,3,140,amber);
    c.corners(48,436,514,140,line);
    c.text(70,462,10,"SISTEMA DE MISSAO",muted,false,2.6f);
    const char* status="AGUARDANDO RUNTIME";
    const char* detail="RUNTIME DO JOGO AINDA NAO INCLUIDO.";
    const char* hint="SEUS ARQUIVOS DO JOGO SERAO NECESSARIOS.";
    Color status_color=amber;
    if(state.runtime_linked) {
        if(state.game_data_missing) {
            status="DADOS DO JOGO AUSENTES";
            detail="GAME.CCI E O MODULO AOT SAO NECESSARIOS.";
            hint="ADICIONE SEUS ARQUIVOS E REABRA O APP.";
        } else if(state.runtime_status<0) {
            status="INICIALIZACAO INTERROMPIDA";
            detail="O RUNTIME ENCERROU COM ERRO.";
            hint="CONSULTE OS LOGS NA PASTA LOCAL DO APP.";
        } else if(state.runtime_status==2) {
            status="SESSAO ENCERRADA";
            detail="O RUNTIME FINALIZOU A EXECUCAO.";
            hint="REABRA O APP PARA UMA NOVA SESSAO.";
            status_color=muted;
        } else if(state.runtime_status==1) {
            status="AGUARDANDO SINAL DE VIDEO";
            detail="RUNTIME INICIADO. NENHUM FRAME RECEBIDO.";
            hint="A IMAGEM DO JOGO APARECERA AQUI.";
            status_color=teal;
        } else {
            status="RUNTIME DISPONIVEL";
            detail="A SESSAO DO JOGO AINDA NAO FOI INICIADA.";
            hint="AGUARDANDO INICIALIZACAO DO RUNTIME.";
            status_color=teal;
        }
    }
    c.text(70,497,23,status,status_color);
    c.text(70,527,12,detail,ink);
    c.text(70,550,11,hint,muted);

    // Static telemetry, not buttons or a fabricated loading/progress indicator.
    c.rect(48,630,1184,50,dark,0.82f);
    c.rect(48,630,1184,1,line,0.65f);
    c.rect(68,650,7,7,state.gamepad_connected?teal:muted);
    c.text(90,649,9,"CONTROLE",muted,false,1.5f);
    c.text(90,668,13,state.gamepad_connected?"CONECTADO":"NAO CONECTADO",state.gamepad_connected?ink:muted);
    if(state.gamepad_connected && state.buttons) c.rect(239,652,5,5,teal);
    c.rect(411,642,1,26,line,0.7f);
    c.text(433,650,9,"APRESENTACAO",muted,false,1.5f);
    c.text(433,669,13,"DIRECTX 12",teal);
    c.text(1001,660,10,"MSR2DS / PORT UWP",muted,false,1.2f);
}
}
