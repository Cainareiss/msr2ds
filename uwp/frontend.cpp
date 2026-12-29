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
    void stroke(float x,float y,float x2,float y2,float thickness,Color color) {
        const float length=std::max(std::abs(x2-x),std::abs(y2-y));
        const int steps=std::max(1,int(std::ceil(length*scale)));
        for (int i=0;i<=steps;++i) {
            const float f=float(i)/steps;
            rect(x+(x2-x)*f-thickness/2,y+(y2-y)*f-thickness/2,thickness,thickness,color);
        }
    }
    // The embedded atlas contains ASCII capitals. Draw Portuguese diacritics
    // with the same strokes as the rest of the interface.
    static char letter(std::string_view& value, char& mark) {
        auto ch=static_cast<unsigned char>(value.front());
        value.remove_prefix(1);
        mark=0;
        if (ch>='a' && ch<='z') return char(ch-'a'+'A');
        if (ch==0xc3 && !value.empty()) {
            const unsigned c=static_cast<unsigned char>(value.front())&0xdfu;
            value.remove_prefix(1);
            switch(c) {
                case 0x87: mark=','; return 'C';
                case 0x83: mark='~'; return 'A';
                case 0x95: mark='~'; return 'O';
                case 0x81: mark='/'; return 'A';
                case 0x89: mark='/'; return 'E';
                case 0x8d: mark='/'; return 'I';
                case 0x93: mark='/'; return 'O';
                case 0x9a: mark='/'; return 'U';
                case 0x82: mark='^'; return 'A';
                case 0x8a: mark='^'; return 'E';
                case 0x94: mark='^'; return 'O';
            }
        }
        return char(ch);
    }
    static float measure(std::string_view value,float em,bool title=false,float tracking=0) {
        const auto& f=font(title);
        float result=0;
        while (!value.empty()) {
            char mark;
            const auto n=std::string_view(font_data::characters).find(letter(value,mark));
            result+=n==std::string_view::npos ? em*0.5f : f.glyphs[n].advance*em/font_data::em+tracking;
        }
        return result;
    }
    void text(float x, float baseline, float em, std::string_view value,
              Color color, bool title=false, float tracking=0) {
        const auto& f=font(title);
        const float zoom=em/font_data::em, pixel_zoom=zoom*scale;
        while (!value.empty()) {
            char mark;
            const char ch=letter(value,mark);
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
            if (mark) {
                const float cx=x+g.advance*zoom/2+(title?em*0.084f:0);
                const float cy=baseline-em*0.85f;
                const float t=std::max(1.0f,em*(title?0.066f:0.045f));
                if (mark==',') {
                    stroke(cx,baseline+em*.04f,cx-em*.05f,baseline+em*.14f,t,color);
                } else if (mark=='~') {
                    stroke(cx-em*.13f,cy,cx-em*.07f,cy-em*.05f,t,color);
                    stroke(cx-em*.07f,cy-em*.05f,cx+em*.07f,cy,t,color);
                    stroke(cx+em*.07f,cy,cx+em*.13f,cy-em*.05f,t,color);
                } else if (mark=='^') {
                    stroke(cx-em*.10f,cy,cx,cy-em*.08f,t,color);
                    stroke(cx,cy-em*.08f,cx+em*.10f,cy,t,color);
                } else stroke(cx-em*.04f,cy,cx+em*.05f,cy-em*.08f,t,color);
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
    const auto& view=state.launcher;
    const bool home=view.page==LauncherPage::Home, mods=view.page==LauncherPage::Mods;
    const bool session=state.runtime_status!=0;
    constexpr Color steel{148,184,182}, selected{255,180,75};
    const auto right=[&](float edge,float y,float size,std::string_view label,Color col,float space=0) {
        c.text(edge-Canvas::measure(label,size,false,space),y,size,label,col,false,space);
    };
    const auto arrow=[&](float x,float y,int direction,Color color) {
        c.stroke(x-direction*3,y-5,x+direction*2,y,1.7f,color);
        c.stroke(x+direction*2,y,x-direction*3,y+5,1.7f,color);
    };
    const auto setting=[&](unsigned row,std::string_view label,std::string_view option={}) {
        const bool active=view.selection==row && !view.busy;
        const float y=336+row*60.0f, width=home ? 402.0f : 530.0f;
        const float end=60+width;
        const Color text=active?dark:ink;
        const Color accent=active?dark:teal;
        // Chamfered selection, independent of the state of the action button.
        c.rect(60,y,width-14,50,active?selected:dark,active?1.0f:0.78f);
        for(int i=0;i<14;++i)
            c.rect(end-14+i,y,1,50-i,active?selected:dark,active?1.0f:0.78f);
        if (!active) {
            c.rect(60,y,2,50,line);
            c.rect(62,y+49,width-16,1,line,0.54f);
        }
        if (active) {
            for (unsigned i=0;i<9;++i) c.rect(79+i,y+17+i,1,17-2*i,dark);
        } else c.rect(81,y+23,5,5,line);
        c.text(105,y+32,home?20:17,label,text,true,home?1.6f:0.8f);
        if (!option.empty()) {
            const float mid=end-101;
            arrow(mid-66,y+25,-1,accent);
            arrow(mid+66,y+25,1,accent);
            c.text(mid-Canvas::measure(option,16,true)/2,y+31,16,option,accent,true);
        } else if (home) {
            const char* index=row==0?"01":row==1?"02":"03";
            right(end-26,y+30,13,index,active?dark:steel,1.0f);
        } else arrow(end-34,y+25,row==2?-1:1,accent);
    };
    // Bound messages supplied by the host to two lines, even for long USB paths.
    const auto notice=[&](std::string_view text,Color color) {
        if (text.empty()) return;
        constexpr float size=14;
        c.rect(61,544,7,7,color);
        for(int row=0;row<2 && !text.empty();++row) {
            auto part=text.substr(0,192);
            const auto newline=part.find('\n');
            if(newline!=std::string_view::npos) part=part.substr(0,newline);
            while (!part.empty() && Canvas::measure(part,size)>502)
                part.remove_suffix(1);
            if (part.empty()) break;
            if (part.size()<text.size() && text[part.size()]!='\n') {
                const auto space=part.rfind(' ');
                if (space!=std::string_view::npos && space>0) part=part.substr(0,space);
            }
            c.text(81,553+row*22.0f,size,part,color);
            text.remove_prefix(part.size());
            while(!text.empty() && (text.front()==' ' || text.front()=='\n')) text.remove_prefix(1);
        }
    };

    c.rect(60,43,4,22,amber);
    c.text(76,58,13,"SR388  /  DARKREIS",ink,false,2.0f);
    c.rect(60,85,1160,1,line,0.56f);
    c.rect(1036,35,184,34,dark,0.84f);
    right(1207,57,12,"XBOX  /  DIRECTX 12",teal,1.4f);

    if (home || session) {
        c.text(65,141,17,"METROID",amber,false,6);
        c.text(55,211,74,"SAMUS",ink,true,1);
        c.text(54,285,74,"RETURNS",ink,true,0.3f);
        c.rect(60,307,62,3,amber);
        c.rect(130,308,330,1,line,0.7f);
    } else {
        c.text(62,147,14,"SAMUS RETURNS  /  SR388",amber,false,3);
        c.text(54,216,51,mods?"MODS":"CONFIGURAÇÕES",ink,true);
        c.rect(60,243,62,3,amber);
        c.rect(130,244,460,1,line,0.7f);
        if (mods) {
            c.text(61,276,16,"IMPORTAR DO USB",teal,false,1.5f);
            c.text(61,306,15,"PASTAS   MSR/MODS   E   MSR/TEXTURES",ink,false,0.7f);
        } else {
            c.text(61,276,16,"VÍDEO",teal,false,1.5f);
            c.text(61,306,15,"AS ALTERAÇÕES SÃO SALVAS AO AJUSTAR.",ink,false,0.7f);
        }
    }

    if (session) {
        const bool running=state.runtime_status==1;
        const bool failed=state.runtime_status<0;
        c.rect(60,354,526,126,dark,0.87f);
        c.corners(60,354,526,126,line);
        c.text(82,398,22,running?"AGUARDANDO SINAL DE VÍDEO":failed?
            "INICIALIZAÇÃO INTERROMPIDA":"SESSÃO ENCERRADA",running?teal:amber,true);
        c.text(82,437,14,running?"O JOGO ESTÁ INICIANDO.":failed?
            "CONSULTE OS LOGS NA PASTA LOCAL DO APP.":"REABRA O APP PARA UMA NOVA SESSÃO.",ink);
    } else if (home) {
        setting(0,"INICIAR");
        setting(1,"MODS");
        setting(2,"CONFIGURAÇÕES");
        if (!view.message.empty()) notice(view.message,view.busy?teal:amber);
        else if (view.busy) notice("VERIFICANDO DADOS...",teal);
        else if (!state.runtime_linked) notice("RUNTIME INDISPONÍVEL NESTA VERSÃO.",amber);
        else if (state.game_data_missing) notice("DADOS DO JOGO AUSENTES.",amber);
        else if (view.game_ready) notice("PRONTO PARA INICIAR",teal);
        else notice("VERIFICANDO DADOS...",steel);
    } else if (mods) {
        setting(0,"IMPORTAR DO USB");
        setting(1,"MODS ROMFS",view.mods_enabled?"ATIVADOS":"DESATIVADOS");
        setting(2,"VOLTAR");
        if (!view.message.empty()) notice(view.message,view.busy?teal:ink);
        else if (view.busy) notice("IMPORTANDO ARQUIVOS...",teal);
        else notice("TEXTURAS HD PODEM SER IMPORTADAS, MAS A APLICAÇÃO NO JOGO AINDA NÃO ESTÁ DISPONÍVEL.",steel);
    } else {
        setting(0,"LIMITE DE FPS",std::to_string(view.fps)+" FPS");
        setting(1,"RESOLUÇÃO DE SAÍDA",view.output_height?std::to_string(view.output_height)+"P":"AUTO");
        setting(2,"VOLTAR");
        if (!view.message.empty()) notice(view.message,ink);
        else if (view.selection==1) notice("AJUSTA A SAÍDA DE VÍDEO. A RESOLUÇÃO INTERNA DO JOGO PERMANECE A MESMA.",steel);
        else notice("O LIMITE É APLICADO AO INICIAR O JOGO. A TAXA REAL DEPENDE DO DESEMPENHO.",steel);
    }

    c.rect(60,617,1160,1,line,0.75f);
    c.rect(60,618,1160,56,dark,0.84f);
    if (!session && !view.busy) {
        const bool pad=state.gamepad_connected;
        float x=79;
        const auto hint=[&](std::string_view key,std::string_view label,Color col) {
            const float bw=Canvas::measure(key,13,true)+18;
            c.rect(x,634,bw,24,col);
            c.text(x+9,651,13,key,dark,true);
            c.text(x+bw+10,651,13,label,ink,false,0.8f);
            x+=bw+Canvas::measure(label,13,false,0.8f)+42;
        };
        hint(pad?"A":"ENTER","SELECIONAR",teal);
        if (!home) hint(pad?"B":"ESC","VOLTAR",amber);
        hint(pad?"D-PAD":"SETAS",home?"NAVEGAR":"NAVEGAR / AJUSTAR",steel);
    } else {
        c.text(80,651,13,view.busy?"AGUARDE":"SAMUS RETURNS",steel,false,2);
    }
    const std::string info=std::to_string(view.fps)+" FPS   /   "+
        (view.output_height?std::to_string(view.output_height)+"P":"AUTO");
    right(1198,652,14,info,teal,1.0f);
}
}
