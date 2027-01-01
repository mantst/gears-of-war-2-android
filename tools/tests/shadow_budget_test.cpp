// Low shadows (gow2_shadow_budget.h) and the rows of the phone menu that choose them.
// Compile with -D__ANDROID__: FindSetting then gives the rows of the phone.
#include "gow2_options_phone.h"
#include "gow2_graphics_quality.h"
#include <cassert>
#include <string>
#include <cstdio>
#include <map>
using namespace rex::glue;
int main(){
 using namespace options;
 auto row=FindSetting("gow2_gfx_ambient_occlusion");
 assert(row && row->apply==Apply::kRestart && row->choices.size()==3);
 assert(row->choices[0].value=="off" && row->choices[1].value=="medium");
 assert(row->choices[2].value=="on" && row->choices[2].label_en=="High");
 assert(FindSetting("gow2_gfx_shadows")->choices.size()==3);
 std::map<std::string_view,std::string> values;
 auto get=[&](std::string_view k){return values[k];};
 for(std::string level:{"off","low","high"}){
   auto v=PhoneShadowValues(level); assert(PhoneShadows(v)==level);
   for(int i=0;i<5;++i) values[graphics_quality::kShadowSettings[i]]=v[i];
   bool budget=shadow_limit::Budget(get);
   assert(budget==(level=="low"));
   for(std::string ao:{"off","medium","on"}){
     values["gow2_gfx_ambient_occlusion"]=ao;
     auto fallback=graphics_quality::Compose(true,get,"",false);
     std::map<std::string,std::string> flags(fallback.begin(),fallback.end());
     assert(flags["AmbientOcclusion"]==(ao=="off"?"0":"1"));
     auto p=graphics_quality::Compose(true,get,"");
     std::map<std::string,std::string> m(p.begin(),p.end());
     assert(m["AmbientOcclusion"]==(!budget && ao=="off"?"0":"1"));
     if(budget || level=="off") assert(m["DynamicShadows"]=="0" && m["LightEnvironmentShadows"]=="0");
     if(level=="high") assert(m["MaxShadowResolution"]=="800" && m["ShadowFilterQualityBias"]=="0" && m["ShadowTexelsPerPixel"]=="1.27324");
   }
 }
 // Medium of earlier versions is Low now.
 assert(PhoneShadows({"on","on","512","1","0"})=="low" && PhoneShadowValues("medium").empty());
 values["gow2_gfx_dynamic_shadows"]=values["gow2_gfx_light_environment_shadows"]="on";
 values["gow2_gfx_max_shadow_resolution"]="512"; values["gow2_gfx_shadow_texels_per_pixel"]="1"; values["gow2_gfx_shadow_filter_quality_bias"]="0";
 assert(shadow_limit::Budget(get));
 puts("Phone rows, 9 setting combinations passed");
}

