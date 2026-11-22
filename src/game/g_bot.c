/*
===========================================================================
Copyright (C) 1999-2005 Id Software, Inc.
Copyright (C) 2000-2013 Darklegion Development
Copyright (C) 2026 Quackulous Modernization Team

This file is part of Tremulous.

Tremulous is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License as
published by the Free Software Foundation; either version 2 of the License,
or (at your option) any later version.

Tremulous is distributed in the hope that it will be
useful, but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with Tremulous; if not, write to the Free Software
Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA  02110-1301  USA
===========================================================================
*/
// g_bot.c -- gameplay side bot spawning, state machine, class progression, and A* navigation

#include "g_local.h"

typedef enum {
  BOT_STATE_RESPAWNING = 0,
  BOT_STATE_ROAMING,
  BOT_STATE_PURSUING,
  BOT_STATE_ATTACKING,
  BOT_STATE_FLEEING,
  BOT_STATE_SHOPPING
} botState_t;

/*
==================
Bot_Spawn
==================
*/
gentity_t *Bot_Spawn( const char *name, team_t team ) {
  int clientNum;
  char userinfo[MAX_INFO_STRING];
  char *denied;
  gentity_t *ent;
  gclient_t *cl;

  clientNum = trap_BotAllocateClient();
  if ( clientNum < 0 ) {
    G_Printf( "Bot_Spawn: server is full, cannot add bot %s\n", name );
    return NULL;
  }

  ent = &g_entities[clientNum];
  cl = &level.clients[clientNum];

  // Construct a valid userinfo string for the bot with a valid 32-hex GUID
  Com_sprintf( userinfo, sizeof(userinfo),
    "name\\%s\\team\\%d\\cl_guid\\000000000000000000000000000000%02x\\ip\\localhost\\cg_stickySpec\\0",
    name, team, clientNum );

  trap_SetUserinfo( clientNum, userinfo );

  denied = ClientConnect( clientNum, qtrue );
  if ( denied ) {
    G_Printf( "Bot_Spawn: ClientConnect rejected bot %s: %s\n", name, denied );
    trap_BotFreeClient( clientNum );
    return NULL;
  }

  ClientBegin( clientNum );

  // Force join team
  G_ChangeTeam( ent, team );

  // Flag the entity shared flags as a bot
  ent->r.svFlags |= SVF_BOT;

  // Initialize bot navigation and progression state
  cl->botState = BOT_STATE_ROAMING;
  cl->currentGoalNode = -1;
  cl->pathLength = 0;
  cl->pathIndex = 0;
  cl->lastPathRecalcTime = 0;
  cl->lastUpgradeCheckTime = 0;
  cl->stuckCount = 0;
  VectorCopy( ent->r.currentOrigin, cl->lastOrigin );

  G_Printf( "Bot %s added to team %d\n", name, team );
  return ent;
}

/*
==================
Bot_FindTarget
==================
*/
static gentity_t *Bot_FindTarget( gentity_t *ent, qboolean *hasLineOfSight, float *targetDist ) {
  gclient_t *client = ent->client;
  int i;
  gentity_t *bestTarget = NULL;
  float closestDist = 999999.0f;
  trace_t tr;
  vec3_t eyePos, targetEye;

  *hasLineOfSight = qfalse;
  *targetDist = closestDist;

  VectorCopy( ent->r.currentOrigin, eyePos );
  eyePos[2] += client->ps.viewheight;

  // 1. Check for enemy players
  for ( i = 0; i < level.maxclients; i++ ) {
    gentity_t *other = &g_entities[i];
    float d;

    if ( !other->inuse || other == ent || !other->client ) {
      continue;
    }

    if ( other->client->pers.teamSelection == TEAM_NONE ||
         other->client->pers.teamSelection == client->pers.teamSelection ||
         other->client->ps.pm_type == PM_DEAD ||
         other->client->ps.pm_type == PM_SPECTATOR ) {
      continue;
    }

    d = Distance( ent->r.currentOrigin, other->r.currentOrigin );
    if ( d < closestDist ) {
      VectorCopy( other->r.currentOrigin, targetEye );
      targetEye[2] += other->client->ps.viewheight;

      trap_Trace( &tr, eyePos, NULL, NULL, targetEye, ent->s.number, MASK_SHOT );
      *hasLineOfSight = ( tr.fraction >= 1.0f || tr.entityNum == other->s.number );

      closestDist = d;
      bestTarget = other;
      *targetDist = d;
    }
  }

  // 2. If no enemy player found, search for enemy base/combat structures
  if ( !bestTarget ) {
    for ( i = MAX_CLIENTS; i < level.num_entities; i++ ) {
      gentity_t *other = &g_entities[i];
      float d;
      qboolean isTargetBuildable = qfalse;

      if ( !other->inuse || other->s.eType != ET_BUILDABLE || other->health <= 0 ) {
        continue;
      }

      if ( client->pers.teamSelection == TEAM_ALIENS ) {
        if ( other->s.modelindex == BA_H_REACTOR ||
             other->s.modelindex == BA_H_SPAWN ||
             other->s.modelindex == BA_H_ARMOURY ||
             other->s.modelindex == BA_H_MGTURRET ||
             other->s.modelindex == BA_H_TESLAGEN ) {
          isTargetBuildable = qtrue;
        }
      } else if ( client->pers.teamSelection == TEAM_HUMANS ) {
        if ( other->s.modelindex == BA_A_OVERMIND ||
             other->s.modelindex == BA_A_SPAWN ||
             other->s.modelindex == BA_A_ACIDTUBE ||
             other->s.modelindex == BA_A_HIVE ) {
          isTargetBuildable = qtrue;
        }
      }

      if ( isTargetBuildable ) {
        d = Distance( ent->r.currentOrigin, other->r.currentOrigin );
        if ( d < closestDist ) {
          VectorCopy( other->r.currentOrigin, targetEye );
          targetEye[2] += 16.0f;

          trap_Trace( &tr, eyePos, NULL, NULL, targetEye, ent->s.number, MASK_SHOT );
          *hasLineOfSight = ( tr.fraction >= 1.0f || tr.entityNum == other->s.number );

          closestDist = d;
          bestTarget = other;
          *targetDist = d;
        }
      }
    }
  }

  return bestTarget;
}

/*
==================
Bot_FindFriendlyArmoury
==================
*/
static gentity_t *Bot_FindFriendlyArmoury( gentity_t *ent ) {
  int i;
  gentity_t *bestArmoury = NULL;
  float bestDist = 999999.0f;

  for ( i = MAX_CLIENTS; i < level.num_entities; i++ ) {
    gentity_t *other = &g_entities[i];
    float d;

    if ( !other->inuse || other->s.eType != ET_BUILDABLE ) {
      continue;
    }

    if ( other->s.modelindex != BA_H_ARMOURY || !other->spawned || !other->powered || other->health <= 0 ) {
      continue;
    }

    d = Distance( ent->r.currentOrigin, other->r.currentOrigin );
    if ( d < bestDist ) {
      bestDist = d;
      bestArmoury = other;
    }
  }

  return bestArmoury;
}

/*
==================
Bot_SellableArmorAndPackValue
==================
*/
static int Bot_SellableArmorAndPackValue( int stats[ ] ) {
  static const upgrade_t armorAndPackUpgrades[] = {
    UP_LIGHTARMOUR, UP_HELMET, UP_BATTPACK, UP_JETPACK
  };
  int i;
  int total = 0;

  for ( i = 0; i < (int)ARRAY_LEN( armorAndPackUpgrades ); i++ ) {
    upgrade_t up = armorAndPackUpgrades[i];
    if ( BG_InventoryContainsUpgrade( up, stats ) && BG_Upgrade( up )->purchasable ) {
      total += BG_Upgrade( up )->price;
    }
  }

  return total;
}

/*
==================
Bot_DesiredHumanWeapon
==================
*/
static weapon_t Bot_DesiredHumanWeapon( gentity_t *ent, int stage, int effectiveCredits ) {
  static const weapon_t stageWeapons[] = {
    WP_LUCIFER_CANNON,
    WP_PULSE_RIFLE,
    WP_CHAINGUN,
    WP_FLAMER,
    WP_MASS_DRIVER,
    WP_LAS_GUN,
    WP_SHOTGUN
  };
  weapon_t curWeapon = (weapon_t)ent->client->ps.stats[ STAT_WEAPON ];
  int curPrice = ( curWeapon != WP_NONE ) ? BG_Weapon( curWeapon )->price : 0;
  int i;

  for ( i = 0; i < (int)ARRAY_LEN( stageWeapons ); i++ ) {
    weapon_t cand = stageWeapons[i];

    if ( cand == WP_LUCIFER_CANNON && ( ent->s.number % 2 ) != 0 ) {
      continue;
    }

    if ( !BG_WeaponAllowedInStage( cand, stage ) || !BG_WeaponIsAllowed( cand ) ) {
      continue;
    }

    if ( !BG_Weapon( cand )->purchasable || BG_Weapon( cand )->price > effectiveCredits ) {
      continue;
    }

    if ( cand != curWeapon && BG_Weapon( cand )->price > curPrice ) {
      return cand;
    }
  }

  return WP_NONE;
}

/*
==================
Bot_NeedsHumanShop
==================
*/
static qboolean Bot_NeedsHumanShop( gentity_t *ent ) {
  gclient_t *client = ent->client;
  weapon_t curWeapon = (weapon_t)client->ps.stats[ STAT_WEAPON ];
  weapon_t desiredWeapon;
  int effectiveCredits;
  int stage = g_humanStage.integer;
  qboolean hasBsuit;

  if ( client->lastUpgradeCheckTime > 0 && level.time < client->lastUpgradeCheckTime + 5000 ) {
    return qfalse;
  }

  if ( !Bot_FindFriendlyArmoury( ent ) ) {
    return qfalse;
  }

  if ( curWeapon != WP_NONE && !BG_Weapon( curWeapon )->infiniteAmmo &&
       client->ps.ammo <= 0 && client->ps.clips <= 0 ) {
    return qtrue;
  }

  effectiveCredits = client->pers.credit +
    ( ( curWeapon != WP_NONE && BG_Weapon( curWeapon )->purchasable ) ? BG_Weapon( curWeapon )->price : 0 );
  desiredWeapon = Bot_DesiredHumanWeapon( ent, stage, effectiveCredits );
  if ( desiredWeapon != WP_NONE ) {
    return qtrue;
  }

  hasBsuit = BG_InventoryContainsUpgrade( UP_BATTLESUIT, client->ps.stats );
  if ( !hasBsuit &&
       BG_UpgradeAllowedInStage( UP_BATTLESUIT, stage ) &&
       BG_UpgradeIsAllowed( UP_BATTLESUIT ) &&
       client->pers.credit + Bot_SellableArmorAndPackValue( client->ps.stats ) >= BSUIT_PRICE ) {
    return qtrue;
  }

  if ( !hasBsuit ) {
    if ( !BG_InventoryContainsUpgrade( UP_LIGHTARMOUR, client->ps.stats ) &&
         BG_UpgradeAllowedInStage( UP_LIGHTARMOUR, stage ) &&
         BG_UpgradeIsAllowed( UP_LIGHTARMOUR ) &&
         client->pers.credit >= LIGHTARMOUR_PRICE ) {
      return qtrue;
    }

    if ( !BG_InventoryContainsUpgrade( UP_HELMET, client->ps.stats ) &&
         BG_UpgradeAllowedInStage( UP_HELMET, stage ) &&
         BG_UpgradeIsAllowed( UP_HELMET ) &&
         client->pers.credit >= HELMET_PRICE ) {
      return qtrue;
    }

    if ( !BG_InventoryContainsUpgrade( UP_BATTPACK, client->ps.stats ) &&
         !BG_InventoryContainsUpgrade( UP_JETPACK, client->ps.stats ) &&
         BG_UpgradeAllowedInStage( UP_BATTPACK, stage ) &&
         BG_UpgradeIsAllowed( UP_BATTPACK ) &&
         client->pers.credit >= BATTPACK_PRICE ) {
      weapon_t activeOrPending = ( desiredWeapon != WP_NONE ) ? desiredWeapon : curWeapon;
      if ( activeOrPending != WP_NONE && BG_Weapon( activeOrPending )->usesEnergy ) {
        return qtrue;
      }
    }
  }

  return qfalse;
}

/*
==================
Bot_TryHumanShopping
==================
*/
static void Bot_TryHumanShopping( gentity_t *ent ) {
  gclient_t *client = ent->client;
  int stage = g_humanStage.integer;
  weapon_t curWeapon;
  weapon_t desiredWeapon;
  int effectiveCredits;

  client->lastUpgradeCheckTime = level.time;

  // 1. Stage 3 Battlesuit
  if ( !BG_InventoryContainsUpgrade( UP_BATTLESUIT, client->ps.stats ) &&
       BG_UpgradeAllowedInStage( UP_BATTLESUIT, stage ) &&
       BG_UpgradeIsAllowed( UP_BATTLESUIT ) &&
       client->pers.credit + Bot_SellableArmorAndPackValue( client->ps.stats ) >= BSUIT_PRICE ) {
    static const upgrade_t slotConflicts[] = {
      UP_LIGHTARMOUR, UP_HELMET, UP_BATTPACK, UP_JETPACK
    };
    int i;
    for ( i = 0; i < (int)ARRAY_LEN( slotConflicts ); i++ ) {
      if ( BG_InventoryContainsUpgrade( slotConflicts[i], client->ps.stats ) ) {
        (void)G_TrySellUpgrade( ent, slotConflicts[i] );
      }
    }
    if ( G_TryBuyUpgrade( ent, UP_BATTLESUIT ) ) {
      G_Printf( "Bot %s bought %s\n", client->pers.netname, BG_Upgrade( UP_BATTLESUIT )->name );
    }
  }

  // 2. Light Armour & Helmet (if not wearing Battlesuit)
  if ( !BG_InventoryContainsUpgrade( UP_BATTLESUIT, client->ps.stats ) ) {
    if ( G_TryBuyUpgrade( ent, UP_LIGHTARMOUR ) ) {
      G_Printf( "Bot %s bought %s\n", client->pers.netname, BG_Upgrade( UP_LIGHTARMOUR )->name );
    }
    if ( G_TryBuyUpgrade( ent, UP_HELMET ) ) {
      G_Printf( "Bot %s bought %s\n", client->pers.netname, BG_Upgrade( UP_HELMET )->name );
    }
  }

  // 3. Weapon upgrade
  curWeapon = (weapon_t)client->ps.stats[ STAT_WEAPON ];
  effectiveCredits = client->pers.credit +
    ( ( curWeapon != WP_NONE && BG_Weapon( curWeapon )->purchasable ) ? BG_Weapon( curWeapon )->price : 0 );
  desiredWeapon = Bot_DesiredHumanWeapon( ent, stage, effectiveCredits );
  if ( desiredWeapon != WP_NONE ) {
    if ( curWeapon != WP_NONE && curWeapon != WP_BLASTER && BG_Weapon( curWeapon )->purchasable ) {
      (void)G_TrySellWeapon( ent, curWeapon );
    }
    if ( G_TryBuyWeapon( ent, desiredWeapon ) ) {
      G_Printf( "Bot %s bought %s\n", client->pers.netname, BG_Weapon( desiredWeapon )->name );
    }
  }

  // 4. Battpack for energy weapons (if not wearing Battlesuit or Jetpack)
  curWeapon = (weapon_t)client->ps.stats[ STAT_WEAPON ];
  if ( !BG_InventoryContainsUpgrade( UP_BATTLESUIT, client->ps.stats ) &&
       !BG_InventoryContainsUpgrade( UP_BATTPACK, client->ps.stats ) &&
       !BG_InventoryContainsUpgrade( UP_JETPACK, client->ps.stats ) &&
       curWeapon != WP_NONE &&
       BG_Weapon( curWeapon )->usesEnergy ) {
    if ( G_TryBuyUpgrade( ent, UP_BATTPACK ) ) {
      G_Printf( "Bot %s bought %s\n", client->pers.netname, BG_Upgrade( UP_BATTPACK )->name );
    }
  }

  // 5. Ammo restock
  curWeapon = (weapon_t)client->ps.stats[ STAT_WEAPON ];
  if ( curWeapon != WP_NONE &&
       !BG_Weapon( curWeapon )->infiniteAmmo &&
       !BG_WeaponIsFull( curWeapon, client->ps.stats, client->ps.ammo, client->ps.clips ) ) {
    (void)G_TryBuyUpgrade( ent, UP_AMMO );
  }
}

/*
==================
Bot_TryAlienProgression
==================
*/
static qboolean Bot_TryAlienProgression( gentity_t *ent ) {
  static const class_t alienTiers[] = {
    PCL_ALIEN_LEVEL4,
    PCL_ALIEN_LEVEL3_UPG,
    PCL_ALIEN_LEVEL3,
    PCL_ALIEN_LEVEL2_UPG,
    PCL_ALIEN_LEVEL2,
    PCL_ALIEN_LEVEL1_UPG,
    PCL_ALIEN_LEVEL1
  };
  gclient_t *client = ent->client;
  class_t currentClass = client->pers.classSelection;
  int currentValue = BG_Class( currentClass )->value;
  int i;

  if ( level.time < client->lastUpgradeCheckTime + 1000 ) {
    return qfalse;
  }

  client->lastUpgradeCheckTime = level.time;

  if ( !G_Overmind() || ( client->ps.eFlags & EF_WALLCLIMB ) ) {
    return qfalse;
  }

  for ( i = 0; i < (int)ARRAY_LEN( alienTiers ); i++ ) {
    class_t cand = alienTiers[i];

    if ( BG_Class( cand )->value <= currentValue ) {
      continue;
    }

    if ( BG_ClassCanEvolveFromTo( currentClass, cand, client->pers.credit, g_alienStage.integer, 0 ) < 0 ) {
      continue;
    }

    if ( G_TryEvolveClass( ent, cand ) ) {
      G_Printf( "Bot %s evolved to %s\n", client->pers.netname, BG_Class( cand )->name );
      return qtrue;
    }
  }

  return qfalse;
}

/*
==================
Bot_SetCmdAngles
==================
*/
static void Bot_SetCmdAngles( usercmd_t *cmd, const gclient_t *client, const vec3_t angles ) {
  cmd->angles[ PITCH ] = ANGLE2SHORT( angles[ PITCH ] ) - client->ps.delta_angles[ PITCH ];
  cmd->angles[ YAW ]   = ANGLE2SHORT( angles[ YAW ] ) - client->ps.delta_angles[ YAW ];
  cmd->angles[ ROLL ]  = 0;
}

/*
==================
Bot_Think
==================
*/
void Bot_Think( gentity_t *ent ) {
  usercmd_t cmd;
  gclient_t *client;
  gentity_t *target = NULL;
  qboolean hasLOS = qfalse;
  float targetDist = 999999.0f;
  team_t team;
  vec3_t moveTarget;
  qboolean hasMoveTarget = qfalse;
  int clientNum;

  client = ent->client;
  if ( !client || client->pers.connected != CON_CONNECTED ) {
    return;
  }

  clientNum = (int)( ent - g_entities );
  team = client->pers.teamSelection;

  // Handle team assignment
  if ( team == TEAM_NONE ) {
    G_ChangeTeam( ent, TEAM_HUMANS );
    return;
  }

  // Handle spawn queue entry while spectating/locked
  if ( client->sess.spectatorState != SPECTATOR_NOT ) {
    if ( team == TEAM_ALIENS && !G_SearchSpawnQueue( &level.alienSpawnQueue, clientNum ) ) {
      if ( BG_ClassIsAllowed( PCL_ALIEN_LEVEL0 ) &&
           BG_ClassAllowedInStage( PCL_ALIEN_LEVEL0, g_alienStage.integer ) ) {
        if ( G_PushSpawnQueue( &level.alienSpawnQueue, clientNum ) ) {
          client->pers.classSelection = PCL_ALIEN_LEVEL0;
          client->ps.stats[ STAT_CLASS ] = PCL_ALIEN_LEVEL0;
        }
      }
    } else if ( team == TEAM_HUMANS && !G_SearchSpawnQueue( &level.humanSpawnQueue, clientNum ) ) {
      if ( BG_WeaponIsAllowed( WP_MACHINEGUN ) ) {
        if ( G_PushSpawnQueue( &level.humanSpawnQueue, clientNum ) ) {
          client->pers.humanItemSelection = WP_MACHINEGUN;
          client->pers.classSelection = PCL_HUMAN;
          client->ps.stats[ STAT_CLASS ] = PCL_HUMAN;
        }
      }
    }

    memset( &cmd, 0, sizeof(cmd) );
    cmd.serverTime = level.time;
    client->pers.cmd = cmd;
    ClientThink_real( ent );
    return;
  }

  // Wait cleanly while dead until ClientEndFrame calls respawn()
  if ( client->ps.stats[ STAT_HEALTH ] <= 0 || client->ps.pm_type == PM_DEAD ) {
    memset( &cmd, 0, sizeof(cmd) );
    cmd.serverTime = level.time;
    client->pers.cmd = cmd;
    ClientThink_real( ent );
    return;
  }

  // Human self-care: use medkit when injured and fall back to blaster when dry
  if ( team == TEAM_HUMANS ) {
    weapon_t curPrimary = (weapon_t)client->ps.stats[ STAT_WEAPON ];

    if ( client->ps.stats[ STAT_HEALTH ] <= 55 &&
         BG_InventoryContainsUpgrade( UP_MEDKIT, client->ps.stats ) &&
         !( client->ps.stats[ STAT_STATE ] & SS_HEALING_2X ) ) {
      BG_ActivateUpgrade( UP_MEDKIT, client->ps.stats );
    }

    if ( curPrimary != WP_NONE &&
         !BG_Weapon( curPrimary )->infiniteAmmo &&
         client->ps.ammo <= 0 &&
         client->ps.clips <= 0 &&
         client->ps.weapon != WP_BLASTER ) {
      G_ForceWeaponChange( ent, WP_BLASTER );
    }
  }

  memset( &cmd, 0, sizeof(cmd) );
  cmd.serverTime = level.time;

  // Find combat/objective target
  target = Bot_FindTarget( ent, &hasLOS, &targetDist );

  // Determine state (scale flee threshold so 25 HP Dretches do not flee at full health)
  if ( client->ps.stats[ STAT_MAX_HEALTH ] > 30 &&
       client->ps.stats[ STAT_HEALTH ] * 4 <= client->ps.stats[ STAT_MAX_HEALTH ] ) {
    client->botState = BOT_STATE_FLEEING;
  } else if ( target && hasLOS && targetDist < ( team == TEAM_ALIENS ? 250.0f : 800.0f ) ) {
    client->botState = BOT_STATE_ATTACKING;
  } else if ( team == TEAM_HUMANS && Bot_NeedsHumanShop( ent ) ) {
    if ( G_BuildableRange( client->ps.origin, 100, BA_H_ARMOURY ) ) {
      Bot_TryHumanShopping( ent );
      client->botState = target ? BOT_STATE_PURSUING : BOT_STATE_ROAMING;
    } else {
      client->botState = BOT_STATE_SHOPPING;
    }
  } else if ( target ) {
    client->botState = BOT_STATE_PURSUING;
  } else {
    client->botState = BOT_STATE_ROAMING;
  }

  // Alien class evolution when not actively fighting or fleeing
  if ( team == TEAM_ALIENS &&
       client->botState != BOT_STATE_ATTACKING &&
       client->botState != BOT_STATE_FLEEING ) {
    if ( Bot_TryAlienProgression( ent ) ) {
      return;
    }
  }

  // Combat Execution (Attacking state)
  if ( client->botState == BOT_STATE_ATTACKING && target ) {
    vec3_t dir, angles, targetPos;
    class_t currentClass = client->pers.classSelection;

    VectorCopy( target->r.currentOrigin, targetPos );
    if ( target->client ) {
      targetPos[2] += target->client->ps.viewheight * 0.5f;
    } else if ( target->s.eType == ET_BUILDABLE ) {
      targetPos[2] += 16.0f;
    }
    VectorSubtract( targetPos, ent->r.currentOrigin, dir );
    vectoangles( dir, angles );

    Bot_SetCmdAngles( &cmd, client, angles );

    cmd.buttons |= BUTTON_ATTACK;

    if ( team == TEAM_HUMANS &&
         client->ps.weapon == WP_LUCIFER_CANNON &&
         client->ps.stats[ STAT_MISC ] >= LCANNON_CHARGE_TIME_MAX / 2 ) {
      cmd.buttons &= ~BUTTON_ATTACK; // Release charged shot before overcharge
    }

    // Movement: Aliens charge in and use class secondary abilities; humans maintain standoff range
    if ( team == TEAM_ALIENS ) {
      cmd.forwardmove = 127;
      if ( ( currentClass == PCL_ALIEN_LEVEL3 || currentClass == PCL_ALIEN_LEVEL3_UPG ) &&
           targetDist > 120.0f && targetDist < 320.0f ) {
        cmd.buttons |= BUTTON_ATTACK2; // Pounce
      } else if ( currentClass == PCL_ALIEN_LEVEL2_UPG &&
                  targetDist > 100.0f && targetDist < 200.0f ) {
        cmd.buttons |= BUTTON_ATTACK2; // Area zap
      } else if ( currentClass == PCL_ALIEN_LEVEL4 &&
                  targetDist > 140.0f && targetDist < 350.0f ) {
        cmd.buttons |= BUTTON_ATTACK2; // Trample
      }
    } else {
      if ( targetDist < 250.0f ) {
        cmd.forwardmove = -127; // Back up
      } else if ( targetDist > 500.0f ) {
        cmd.forwardmove = 127; // Approach
      }
      // Strafe during gunfights
      cmd.rightmove = ( ( ( level.time / 500 ) + ent->s.number ) % 2 ) ? 127 : -127;
    }
  } else {
    // Navigation via A* Waypoints (plus direct final approach to Armoury when shopping)
    int goalNode = -1;
    gentity_t *armoury = NULL;

    if ( client->botState == BOT_STATE_SHOPPING ) {
      armoury = Bot_FindFriendlyArmoury( ent );
      if ( armoury ) {
        float armouryDist = Distance( ent->r.currentOrigin, armoury->r.currentOrigin );
        if ( armouryDist <= 600.0f ) {
          trace_t tr;
          vec3_t start, end;
          VectorCopy( ent->r.currentOrigin, start );
          VectorCopy( armoury->r.currentOrigin, end );
          start[2] += 24.0f;
          end[2] += 24.0f;
          trap_Trace( &tr, start, NULL, NULL, end, ent->s.number, MASK_SOLID );
          if ( tr.fraction >= 1.0f || tr.entityNum == armoury->s.number ) {
            VectorCopy( armoury->r.currentOrigin, moveTarget );
            hasMoveTarget = qtrue;
          }
        }

        if ( !hasMoveTarget ) {
          goalNode = NAV_FindNearestWaypoint( armoury->r.currentOrigin, 400.0f, 0, 0 );
        }
      }
    }

    if ( !hasMoveTarget ) {
      // 1. Choose goal node
      if ( goalNode < 0 ) {
        if ( client->botState == BOT_STATE_FLEEING ) {
          int baseFlag = ( team == TEAM_ALIENS ) ? WPF_ALIEN_BASE : WPF_HUMAN_BASE;
          goalNode = NAV_FindNearestWaypoint( ent->r.currentOrigin, 0.0f, baseFlag, 0 );
        } else if ( client->botState == BOT_STATE_PURSUING && target ) {
          goalNode = NAV_FindNearestWaypoint( target->r.currentOrigin, 400.0f, 0, 0 );
        }
      }

      // Default roaming goal
      if ( goalNode < 0 ) {
        if ( g_navGraph.numWaypoints > 0 ) {
          int enemyBaseFlag = ( team == TEAM_ALIENS ) ? WPF_HUMAN_BASE : WPF_ALIEN_BASE;
          goalNode = NAV_FindNearestWaypoint( ent->r.currentOrigin, 0.0f, enemyBaseFlag, 0 );
          if ( goalNode < 0 ) {
            goalNode = ( ent->s.number * 7 + ( level.time / 10000 ) ) % g_navGraph.numWaypoints;
          }
        }
      }

      // 2. Recalculate A* path if goal changed or interval expired
      if ( goalNode >= 0 && ( client->currentGoalNode != goalNode ||
                              client->pathLength == 0 ||
                              client->pathIndex >= client->pathLength ||
                              level.time > client->lastPathRecalcTime + 2000 ) ) {
        int startNode = NAV_FindNearestWaypoint( ent->r.currentOrigin, 400.0f, 0, 0 );
        if ( startNode >= 0 ) {
          client->pathLength = NAV_FindPath( startNode, goalNode, team, client->currentPath, NAV_PATH_MAX_NODES );
          client->pathIndex = 0;
          client->currentGoalNode = goalNode;
          client->lastPathRecalcTime = level.time;
        }
      }

      // 3. Follow path waypoints
      if ( client->pathLength > 0 && client->pathIndex < client->pathLength ) {
        int currentWpIndex = client->currentPath[client->pathIndex];
        bot_waypoint_t *wp = &g_navGraph.waypoints[currentWpIndex];
        float distToWp = Distance( ent->r.currentOrigin, wp->origin );

        // If reached waypoint, advance to next
        if ( distToWp < 48.0f ) {
          client->pathIndex++;
          if ( client->pathIndex < client->pathLength ) {
            wp = &g_navGraph.waypoints[client->currentPath[client->pathIndex]];
          }
        }

        // Line-of-sight shortcutting: check if next waypoint is visible
        if ( client->pathIndex + 1 < client->pathLength ) {
          int nextWpIndex = client->currentPath[client->pathIndex + 1];
          bot_waypoint_t *nextWp = &g_navGraph.waypoints[nextWpIndex];
          trace_t tr;
          vec3_t start, end;
          VectorCopy( ent->r.currentOrigin, start );
          VectorCopy( nextWp->origin, end );
          start[2] += 16.0f;
          end[2] += 16.0f;
          trap_Trace( &tr, start, NULL, NULL, end, ent->s.number, MASK_PLAYERSOLID );
          if ( tr.fraction >= 1.0f && !tr.startsolid && !tr.allsolid ) {
            client->pathIndex++;
            wp = nextWp;
          }
        }

        VectorCopy( wp->origin, moveTarget );
        hasMoveTarget = qtrue;

        // Jump if waypoint is flagged WPF_JUMP
        if ( wp->flags & WPF_JUMP ) {
          cmd.upmove = 127;
        }
      }
    }

    if ( client->botState == BOT_STATE_SHOPPING && armoury &&
         ( !hasMoveTarget || client->pathLength <= 1 || client->pathIndex >= client->pathLength ) ) {
      VectorCopy( armoury->r.currentOrigin, moveTarget );
      hasMoveTarget = qtrue;
    }

    // 4. Steer towards moveTarget
    if ( hasMoveTarget ) {
      vec3_t dir, angles;
      VectorSubtract( moveTarget, ent->r.currentOrigin, dir );
      vectoangles( dir, angles );

      Bot_SetCmdAngles( &cmd, client, angles );
      cmd.forwardmove = 127;
    } else {
      // Fallback wandering rotation
      vec3_t angles;
      angles[0] = 0.0f;
      angles[1] = client->ps.viewangles[ YAW ] + 5.0f;
      angles[2] = 0.0f;
      Bot_SetCmdAngles( &cmd, client, angles );
      cmd.forwardmove = 127;
    }

    // 5. Anti-stuck detection
    if ( Distance( ent->r.currentOrigin, client->lastOrigin ) < 5.0f ) {
      client->stuckCount++;
      if ( client->stuckCount > 10 ) { // ~1 second stuck
        cmd.upmove = 127; // Jump
        cmd.rightmove = ( rand() % 2 ) ? 127 : -127;
        if ( client->stuckCount > 25 ) {
          // Force path recalculation
          client->pathLength = 0;
          client->lastPathRecalcTime = 0;
          client->stuckCount = 0;
        }
      }
    } else {
      client->stuckCount = 0;
    }
    VectorCopy( ent->r.currentOrigin, client->lastOrigin );
  }

  // Copy command to client session
  client->pers.cmd = cmd;

  // Run the physics/movement tick
  ClientThink_real( ent );
}

/*
==================
G_CheckBotCount
==================
*/
void G_CheckBotCount( void ) {
  int i;
  int current_bots = 0;
  int alien_count = 0;
  int human_count = 0;
  int needed_bots = g_bot_count.integer;

  if ( needed_bots > level.maxclients ) {
    needed_bots = level.maxclients;
  }

  // Count active bots and team totals
  for ( i = 0; i < level.maxclients; i++ ) {
    gentity_t *ent = &g_entities[i];
    if ( ent->inuse && ent->client ) {
      if ( ent->r.svFlags & SVF_BOT ) {
        current_bots++;
      }
      if ( ent->client->pers.teamSelection == TEAM_ALIENS ) {
        alien_count++;
      } else if ( ent->client->pers.teamSelection == TEAM_HUMANS ) {
        human_count++;
      }
    }
  }

  // Spawn bots if we don't have enough
  if ( current_bots < needed_bots ) {
    int to_spawn = needed_bots - current_bots;
    for ( i = 0; i < to_spawn; i++ ) {
      char name[32];
      team_t team;
      if ( g_bot_team.integer == 1 ) {
        team = TEAM_ALIENS;
      } else if ( g_bot_team.integer == 2 ) {
        team = TEAM_HUMANS;
      } else if ( alien_count <= human_count ) {
        team = TEAM_ALIENS;
        alien_count++;
      } else {
        team = TEAM_HUMANS;
        human_count++;
      }
      Com_sprintf( name, sizeof(name), "Bot_%d", rand() % 1000 );
      Bot_Spawn( name, team );
    }
  }
  // Remove bots if we have too many
  else if ( current_bots > needed_bots ) {
    int to_remove = current_bots - needed_bots;
    for ( i = level.maxclients - 1; i >= 0; i-- ) {
      gentity_t *ent = &g_entities[i];
      if ( ent->inuse && ent->client && ( ent->r.svFlags & SVF_BOT ) ) {
        trap_BotFreeClient( i );
        to_remove--;
        if ( to_remove <= 0 ) {
          break;
        }
      }
    }
  }
}
