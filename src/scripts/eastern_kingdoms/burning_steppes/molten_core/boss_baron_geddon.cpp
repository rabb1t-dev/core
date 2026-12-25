/* Copyright (C) 2006 - 2009 ScriptDev2 <https://scriptdev2.svn.sourceforge.net/>
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
 */

/* ScriptData
SDName: Boss_Baron_Geddon
SD%Complete: 100
SDComment:
SDCategory: Molten Core
EndScriptData */

#include "scriptPCH.h"
#include "molten_core.h"

#define EMOTE_SERVICE               8253

#define SPELL_INFERNO               19695
#define SPELL_IGNITEMANA            19659
#define SPELL_LIVINGBOMB            20475
#define SPELL_ARMAGEDDOM            20478

struct boss_baron_geddonAI : public ScriptedAI
{
    boss_baron_geddonAI(Creature* pCreature) : ScriptedAI(pCreature)
    {
        m_pInstance = (ScriptedInstance*)pCreature->GetInstanceData();
        Reset();
    }

    uint32 m_uiIgniteManaTimer;
    uint32 m_uiLivingBombTimer;
    uint32 m_uiInfernoTimer;
    uint32 m_uiInfernoAltTimer;
    uint32 m_uiRestoreTargetTimer;
    uint32 InfCount;
    uint32 Tick;
    bool m_bInferno;
    bool m_bArmageddon;

    ScriptedInstance* m_pInstance;

    void Reset() override
    {
        // Classic logs (BigWigs, DBM): Ignite Mana first about 6 s then 26-44 s; Living Bomb
        // 11-30 s; Inferno 21-29 s.
        // Classic Era logs (WarcraftLogs, 9 fights): Ignite Mana first 6.5-20 s, Living Bomb
        // 11-21 s, Inferno 11-18 s.
        m_uiIgniteManaTimer    = urand(6500, 20000);
        m_uiLivingBombTimer    = urand(11000, 21000);
        m_uiInfernoTimer       = urand(11000, 18000);
        m_uiRestoreTargetTimer = 0;
        m_bInferno             = false;
        m_bArmageddon          = false;

        if (m_pInstance && m_creature->IsAlive())
            m_pInstance->SetData(TYPE_GEDDON, NOT_STARTED);

        m_creature->ClearUnitState(UNIT_STATE_ROOT);
        SetCombatMovement(true);
    }

    void Aggro(Unit* pWho) override
    {
        if (m_pInstance)
            m_pInstance->SetData(TYPE_GEDDON, IN_PROGRESS);
        m_creature->SetInCombatWithZone();
    }

    void JustDied(Unit* pKiller) override
    {
        if (m_pInstance)
            m_pInstance->SetData(TYPE_GEDDON, DONE);
    }

    void UpdateAI(uint32 const diff) override
    {
        if (!m_creature->SelectHostileTarget() || !m_creature->GetVictim())
            return;

        if (m_bArmageddon)
            return;

        // Armageddon at 2%, not 5% (cmangos; the 2006 wowwiki page). See docs/molten-core-server-audit.md.
        if (!m_bArmageddon)
        {
            if (m_creature->GetHealthPercent() < 2.0f)
            {
                m_creature->InterruptNonMeleeSpells(true);
                SetCombatMovement(false);
                //m_creature->SetTargetGuid(ObjectGuid());
                m_creature->CastSpell(m_creature, SPELL_ARMAGEDDOM, true);
                DoScriptText(EMOTE_SERVICE, m_creature);
                m_bArmageddon = true;
                return;
            }
        }

        // Inferno damage increases with each tick. Nothing else is cast while it burns.
        if (m_bInferno)
        {
            // Eight pulses at one to eight seconds, all of them inside the eight second aura that
            // roots him. The tick used to restart from zero after each pulse, dropping whatever the
            // update had run past the second, so the pulses drifted to about 1.08 seconds apart and
            // the last one -- 5000 fire -- landed 0.6 seconds after the aura and its root were gone.
            // He had walked nine and a half yards towards his victim by then and fired it from
            // there, into the raid standing correctly outside where he had been: 25 dead in one
            // tick. The remainder is now carried over, and if the aura still ends first the last
            // pulse goes off on that update, from where he stood.
            bool const auraGone = !m_creature->HasAura(SPELL_INFERNO);
            if (Tick >= 1000 || (auraGone && InfCount == 7))
            {
                int Damage = 0;
                switch (InfCount)
                {
                    case 0:
                    case 1:
                        Damage = 500;
                        break;
                    case 2:
                    case 3:
                        Damage = 1000;
                        break;
                    case 4:
                    case 5:
                        Damage = 2000;
                        break;
                    case 6:
                        Damage = 3000;
                        break;
                    case 7:
                        Damage = 5000;
                        m_bInferno = false;
                        m_creature->ClearUnitState(UNIT_STATE_ROOT);
                        break;
                }
                m_creature->CastCustomSpell(m_creature, 19698, Damage, {}, {}, true);
                InfCount++;
                Tick = Tick >= 1000 ? Tick - 1000 : 0;
            }
            Tick += diff;
            return;
        }

        if (m_uiLivingBombTimer < diff)
        {
            if (Unit* pTarget = m_creature->SelectAttackingTarget(ATTACKING_TARGET_RANDOM, 0, nullptr, SELECT_FLAG_PLAYER))
            {
                if (DoCastSpellIfCan(pTarget, SPELL_LIVINGBOMB) == CAST_OK)
                {
                    m_creature->SetInFront(pTarget);
                    m_creature->SetTargetGuid(pTarget->GetObjectGuid());
                    m_uiLivingBombTimer = urand(13000, 23000);   // Era: 13-23 s
                    m_uiRestoreTargetTimer = 800;
                }
            }
        }
        else
            m_uiLivingBombTimer -= diff;

        // Restore original target after casting Living Bomb on someone
        if (m_uiRestoreTargetTimer)
        {
            if (m_uiRestoreTargetTimer <= diff)
            {
                if (Unit* pTarget = m_creature->GetVictim())
                {
                    m_creature->SetInFront(pTarget);
                    m_creature->SetTargetGuid(pTarget->GetObjectGuid());
                    m_uiRestoreTargetTimer = 0;
                }
            }
            else
                m_uiRestoreTargetTimer -= diff;
        }

        if (m_uiIgniteManaTimer < diff)
        {
            if (DoCastSpellIfCan(m_creature, SPELL_IGNITEMANA) == CAST_OK)
                m_uiIgniteManaTimer = urand(27500, 42500);       // Era: 27.5-42 s
        }
        else
            m_uiIgniteManaTimer -= diff;

        if (m_uiInfernoTimer < diff)
        {
            if (DoCastSpellIfCan(m_creature, SPELL_INFERNO) == CAST_OK)
            {
                m_uiInfernoTimer = urand(23000, 32500);          // Era: 23-32.5 s
                InfCount = 0;
                // The aura ticks every second from one second in, not on the cast itself.
                Tick = 0;
                m_bInferno = true;
                m_creature->AddUnitState(UNIT_STATE_ROOT);
            }
        }
        else
            m_uiInfernoTimer -= diff;



        DoMeleeAttackIfReady();
    }
};

CreatureAI* GetAI_boss_baron_geddon(Creature* pCreature)
{
    return new boss_baron_geddonAI(pCreature);
}

void AddSC_boss_baron_geddon()
{
    Script* newscript;
    newscript = new Script;
    newscript->Name = "boss_baron_geddon";
    newscript->GetAI = &GetAI_boss_baron_geddon;
    newscript->RegisterSelf();
}
