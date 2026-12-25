local combat = createCombatObject()
setCombatParam(combat, COMBAT_PARAM_TYPE, COMBAT_HEALING)
setCombatParam(combat, COMBAT_PARAM_EFFECT, CONST_ME_MAGIC_BLUE)
setCombatParam(combat, COMBAT_PARAM_AGGRESSIVE, false)
setCombatParam(combat, COMBAT_PARAM_TARGETCASTERORTOPMOST, true)
setCombatParam(combat, COMBAT_PARAM_DISPEL, CONDITION_PARALYZE)
	setCombatFormula(combat, COMBAT_FORMULA_LEVELMAGIC, 1, 42, 1, 90, 5, 5, 6.8, 12.9)

function onCastSpell(cid, var)
	return doCombat(cid, combat, var)
end
