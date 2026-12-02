"""Parts v2 - 2026-12-01 content batch: catalogue order of the 34 new parts (ids 37-70) and the extra
sprites the renderer uses for their deployed state. The art itself lives in p_power, p_res, p_misc."""
from . import p_power as P, p_res as R, p_misc as X, p_util2 as U

GROUP = [
    ('solar_tile', P.solar_tile), ('solar_drum', P.solar_drum), ('solar_wing', P.solar_wing),
    ('solar_array', P.solar_array), ('battery_pack', P.battery_pack), ('battery_1', P.battery_1),
    ('battery_2', P.battery_2), ('fuelcell', P.fuelcell), ('rtg', P.rtg),
    ('rcs_quad', R.rcs_quad), ('rcs_single', R.rcs_single), ('mono_radial', R.mono_radial),
    ('mono_1', R.mono_1), ('mono_2', R.mono_2),
    ('drill_small', R.drill_small), ('drill_big', R.drill_big), ('ore_1', R.ore_1), ('ore_2', R.ore_2),
    ('ore_radial', R.ore_radial), ('converter', R.converter),
    ('light_small', X.light_small), ('light_flood', X.light_flood), ('ladder', X.ladder),
    ('ladder_long', X.ladder_long), ('flag_mast', X.flag_mast), ('legs_small', X.legs_small),
    ('legs_big', X.legs_big), ('heatshield_1', X.heatshield_1), ('sidesep_big', X.sidesep_big),
    ('fin_small', X.fin_small), ('fin_large', X.fin_large), ('fairing_1', X.fairing_1),
    ('srb_small', X.srb_small), ('srb_big', X.srb_big),
]

# Deployed-state pieces (looked up by name in source/render/craftdraw_dep.c).
EXTRAS = [
    ('solar_panel', P.solar_panel), ('drill_bit_0', lambda: R.drill_bit(0.0)),
    ('drill_bit_1', lambda: R.drill_bit(0.5)), ('drill_tip', R.drill_tip),
    ('chute_open', lambda: U.chute(True)), ('chute_radial_open', lambda: U.chute_radial(True)),
]
