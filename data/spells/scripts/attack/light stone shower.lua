local combat = createCombatObject()
setCombatParam(combat, COMBAT_PARAM_TYPE, COMBAT_EARTHDAMAGE)
setCombatParam(combat, COMBAT_PARAM_EFFECT, CONST_ME_STONES)
setCombatParam(combat, COMBAT_PARAM_DISTANCEEFFECT, CONST_ANI_EARTH)
setCombatArea(combat, createCombatArea(AREA_CROSS1X1))

function onGetFormulaValues(cid, level, magicLevel)
	local levelDamage = math.min(level, 20) / 5
	local magic = math.min(magicLevel, 20)
	return -(levelDamage + magic * 0.3 + 2), -(levelDamage + magic * 0.45 + 3)
end

setCombatCallback(combat, CALLBACK_PARAM_LEVELMAGICVALUE, "onGetFormulaValues")

function onCastSpell(cid, var)
	return doCombat(cid, combat, var)
end