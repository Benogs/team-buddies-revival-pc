// map48.inc - the 48th map: its design (level_gen: the whole map after "map:", 32 lines of 32, north first) and
// its name in BATTLE SELECT and on its loading picture (level_label, level_loading: 1 or 2 words of
// A D E F G L O R S T U), and the camera of its loading picture (LevelView: eye, at, focal). Our own data.
static const char* const k_map48_name[2] = {"GREAT", "FLOOD"};
static const LevelView k_map48_view = {{1734, 7644, -11886}, {-1500, 256, -3000}, 879};
static const char k_map48_design[] = R"design(# The Great Flood. Donor (art, models, base compound): Quarry, 219;
# rocks and pines, if the map has any, from The Running Lamb, 251. The legend is fourfords.inc's, and
#   =  still water: as ~ without its animation record (16 bytes a cell; the level must fit Quarry's size)
# The map is whole (not turned), row 0 = the north edge.
map:
################################
#====r======t......t======r====#
#=ttfp.fsTP=p......p=PTsf.pftt=#
#=t.f..gsTk=f......f=kTsg..f.t=#
#=f....fsFP=s......s=PFsf....f=#
#=p..f..sT==ssssssss==Ts..f..p=#
#=r...f.s~~r~~~nn~~~r~~s.f...r=#
#=.y...BsnnnYnnnnnnYnnnsB...y.=#
#=ft.ssss~~~t~~nn~~t~~~ssss.tf=#
#==ssss==TF=t=~ZZ~=t=FT==ssss==#
#==PT====Rk===~nn~===kR====TP==#
#=r===PF~=~P=r~nn~r=P~=~FP===r=#
#===RFP==t=p==f..f==p=t==PFR===#
#=t=1TP===r~~~F11F~~~r===PT1=t=#
#=~r~~~~=~Pk22222222kP~=~~~~r~=#
#=nnZnnns1F22xx22xx22F1snnnZnn=#
#=nnZnnns1F22xx22xx22F1snnnZnn=#
#=~r~~~~=~Pk22222222kP~=~~~~r~=#
#=t=1TP===r~~~F11F~~~r===PT1=t=#
#===RFP==t=p==f..f==p=t==PFR===#
#=r===PF~=~P=r~nn~r=P~=~FP===r=#
#==PT====Rk===~nn~===kR====TP==#
#==ssss==TF=t=~ZZ~=t=FT==ssss==#
#=ft.ssss~~~t~~nn~~t~~~ssss.tf=#
#=.y...BsnnnYnnnnnnYnnnsB...y.=#
#=r...f.s~~r~~~nn~~~r~~s.f...r=#
#=p..f..sT==ssssssss==Ts..f..p=#
#=f....fsFP=s......s=PFsf....f=#
#=t.f..gsTk=f......f=kTsg..f.t=#
#=ttfp.fsTP=p......p=PTsf.pftt=#
#====r======t......t======r====#
################################
)design";
