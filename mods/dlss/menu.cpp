#include "../graphics_settings.h"
#include <windows.h>
#include <string>
#include "../../lego-core/lego_menu.h"

namespace {
bool saveError;
const char *page(uint32_t row, uint32_t activate, uint32_t language) {
    bool aa=lego::graphicsSettings::get(L"Mode", 0)==lego::graphicsSettings::dlaa;
    bool fg=lego::graphicsSettings::get(L"FrameGeneration", 0)==2;
    bool raw=lego::graphicsSettings::get(L"UncompressedTextures", 0)!=0;
    bool vivid=static_cast<int>(lego::graphicsSettings::get(L"ColorGrade", 0))>0;
    if(activate && row==1) {
        saveError=!lego::graphicsSettings::set(L"Mode", aa?lego::graphicsSettings::off:lego::graphicsSettings::dlaa);
        if(!saveError)aa=!aa;
    }
    if(activate && row==2 && aa){
        saveError=!lego::graphicsSettings::set(L"FrameGeneration", fg?0:2);
        if(!saveError)fg=!fg;
    }
    if(activate && row==3){
        saveError=!lego::graphicsSettings::set(L"UncompressedTextures", raw?0:1);
        if(!saveError)raw=!raw;
    }
    if(activate && row==4){
        saveError=!lego::graphicsSettings::set(L"ColorGrade", vivid?0:100);
        if(!saveError)vivid=!vivid;
    }
    const char *en=nullptr,*ru=nullptr;
    switch(row){
    case 0:en="Graphics";ru="Графика";break;
    case 1:en=aa?"DLAA: On (after restart)":"DLAA: Off (after restart)";ru=aa?"DLAA: Вкл (после перезапуска)":"DLAA: Выкл (после перезапуска)";break;
    case 2:if(!aa)return nullptr;en=fg?"Frame generation: 2x":"Frame generation: Off";ru=fg?"Генерация кадров: 2x":"Генерация кадров: Выкл";break;
    case 3:en=raw?"Uncompressed textures: On":"Uncompressed textures: Off";ru=raw?"Текстуры без сжатия: Вкл":"Текстуры без сжатия: Выкл";break;
    case 4:en=vivid?"Vivid colors: On (after restart)":"Vivid colors: Off (after restart)";ru=vivid?"Насыщенные цвета: Вкл (после перезапуска)":"Насыщенные цвета: Выкл (после перезапуска)";break;
    default:return nullptr;
    }
    if(saveError && row==0){en="Graphics (save failed)";ru="Графика (ошибка записи)";}
    if(language!=2)return language==1?ru:en;
    static thread_local char ansi[128];
    wchar_t wide[128];
    MultiByteToWideChar(CP_UTF8,0,ru,-1,wide,128);
    WideCharToMultiByte(1251,0,wide,-1,ansi,128,nullptr,nullptr);
    return ansi;
}
}
int __cdecl lego_menu_init_v2(LegoRegisterPage add) {
    return add(page);
}
