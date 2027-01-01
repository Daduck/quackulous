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

  // ClientConnect can silently rename duplicate or prohibited names. Do
  // not create a bot that the host cannot address with the supplied name.
  if ( Q_stricmp( cl->pers.netname, name ) ) {
    G_Printf( "Bot_Spawn: choose another name for %s\n", name );
    Bot_Remove( clientNum );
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

void Bot_Remove( int clientNum ) {
  // Unlike freeing an unconnected bot slot, removing a live client must
  // also leave the team, clear the spawn queue and unlink its entity.
  trap_DropClient( clientNum, "bot removed" );
}

static const char *const botModes[] = { "auto", "attack", "defend", "rally" };

// Both player and dedicated team chat use the same exact phrases. One
// cooldown for the whole team prevents competing orders on successive ticks.
void Bot_TeamOrder( team_t team, const char *message ) {
  botTeamPlan_t *plan;
  botTeamMode_t order;

  if ( ( team != TEAM_ALIENS && team != TEAM_HUMANS ) || level.intermissiontime ||
       level.intermissionQueued || level.pausedTime || level.surrenderTeam == team )
    return;

  if ( !Q_stricmp( message, "bots defend" ) )
    order = BOT_TEAM_DEFEND;
  else if ( !Q_stricmp( message, "bots attack" ) )
    order = BOT_TEAM_ATTACK;
  else if ( !Q_stricmp( message, "bots auto" ) )
    order = BOT_TEAM_AUTO;
  else
    return;

  plan = &level.botPlans[team];
  if ( level.time < plan->nextOrderTime ||
       ( plan->order == order && level.time < plan->orderExpires ) )
    return;

  plan->order = order;
  plan->orderExpires = order == BOT_TEAM_AUTO ? 0 : level.time + 30000;
  plan->nextOrderTime = level.time + 3000;
  G_TeamCommand( team, va( "print \"Combat bots: %s%s\n\"", botModes[order],
                           order == BOT_TEAM_AUTO ? "" : " for 30 seconds" ) );
  if ( g_debugBots.integer )
    G_Printf( "BotOrder: team=%ss order=%s\n", BG_TeamName( team ), botModes[order] );
}

// A spawn can need protection even while it is on cooldown or blocked.
// The ordinary player spawn selector deliberately rejects both cases.
static gentity_t *Bot_GuardSpawn( team_t team, const vec3_t origin ) {
  buildable_t type = team == TEAM_ALIENS ? BA_A_SPAWN : BA_H_SPAWN;
  gentity_t *spawn = NULL, *nearest = NULL;
  const char *name = BG_Buildable( type )->entityName;

  while ( ( spawn = G_Find( spawn, FOFS( classname ), name ) ) != NULL ) {
    if ( spawn->s.eType != ET_BUILDABLE || !spawn->spawned || spawn->health <= 0 )
      continue;
    if ( !nearest || DistanceSquared( origin, spawn->r.currentOrigin ) <
                     DistanceSquared( origin, nearest->r.currentOrigin ) )
      nearest = spawn;
  }
  return nearest;
}

// Check active cores each frame during recovery, even when the combat bots
// are dead. A subsequent loss must start a fresh defense window.
static void Bot_CheckCoreRecovery( team_t team ) {
  botTeamPlan_t *plan = &level.botPlans[team];
  gentity_t *core;

  if ( !plan->coreMissingSince )
    return;
  core = team == TEAM_ALIENS ? G_Overmind() : G_Reactor();
  if ( !core )
    return;
  if ( g_debugBots.integer )
    G_Printf( "BotCore: team=%ss restored=%s entity=%d after=%dms\n", BG_TeamName( team ),
              BG_Buildable( core->s.modelindex )->name, core->s.number,
              level.time - plan->coreMissingSince );
  plan->coreMissingSince = 0;
}

// Only live combat bots call this. A hit on the core temporarily overrides
// any assault. All teammates use the same clock to regroup before a push.
static botTeamMode_t Bot_Strategy( team_t team, const gentity_t *core ) {
  botTeamPlan_t *plan = &level.botPlans[team];
  botTeamMode_t mode;
  qboolean alert = core && core->lastDamageTime > 0 && level.time - core->lastDamageTime < 12000;
  qboolean lostCore = !core && !plan->coreMissingSince;
  int allies = team == TEAM_ALIENS ? level.numLiveAlienClients : level.numLiveHumanClients;

  // A killing hit makes G_Reactor/G_Overmind return NULL immediately.
  // Cover the spawns during recovery, allowing a full build cycle after
  // the initial alarm. Do not deadlock teams that have no builder.
  if ( !core ) {
    buildable_t type = team == TEAM_ALIENS ? BA_A_OVERMIND : BA_H_REACTOR;
    if ( lostCore )
      plan->coreMissingSince = level.time;
    alert = level.time - plan->coreMissingSince < 12000 + BG_Buildable( type )->buildTime;
  }

  if ( level.time >= plan->orderExpires )
    plan->order = BOT_TEAM_AUTO;

  if ( alert )
    mode = BOT_TEAM_DEFEND;
  else if ( plan->order != BOT_TEAM_AUTO )
    mode = plan->order;
  else if ( core && allies > 1 && ( level.time - level.startTime ) % 45000 >= 39000 )
    mode = BOT_TEAM_RALLY;
  else
    mode = BOT_TEAM_ATTACK;

  if ( g_debugBots.integer && ( mode != plan->lastMode || plan->order != plan->lastOrder ||
                                 alert != plan->lastAlert || lostCore ) ) {
    const char *reason = alert ? ( core ? "core" : "missing" ) :
                         plan->order != BOT_TEAM_AUTO ? "order" : "auto";
    G_Printf( "BotStrategy: team=%ss mode=%s reason=%s\n", BG_TeamName( team ), botModes[mode], reason );
    plan->lastMode = mode;
    plan->lastOrder = plan->order;
    plan->lastAlert = alert;
  }
  return mode;
}

/*
==================
Bot_FindTarget
==================
*/
static gentity_t *Bot_FindTarget( gentity_t *ent, botTeamMode_t strategy, const gentity_t *home,
                                  float *targetDist, vec3_t aimDir ) {
  gclient_t *client = ent->client;
  int i;
  gentity_t *bestTarget = NULL;
  float closestDist = client->pers.teamSelection == TEAM_ALIENS ? 600.0f : 800.0f;
  trace_t tr;
  vec3_t eyePos, targetEye;

  BG_GetClientViewOrigin( &client->ps, eyePos );

  // 1. Check for enemy players
  for ( i = 0; i < level.maxclients; i++ ) {
    gentity_t *other = &g_entities[i];
    float d;

    if ( !other->inuse || other == ent || !other->client ) {
      continue;
    }

    if ( other->client->pers.teamSelection == TEAM_NONE ||
         other->client->pers.teamSelection == client->pers.teamSelection ||
         other->client->sess.spectatorState != SPECTATOR_NOT || other->health <= 0 ) {
      continue;
    }

    d = Distance( ent->r.currentOrigin, other->r.currentOrigin );
    if ( d < closestDist ) {
      // On recall, engage close threats en route without chasing players
      // away from the core. Never let a hidden player mask a visible one.
      if ( strategy != BOT_TEAM_ATTACK && d > 220.0f &&
           ( !home || Distance( home->r.currentOrigin, other->r.currentOrigin ) > 480.0f ) )
        continue;
      BG_GetClientViewOrigin( &other->client->ps, targetEye );

      trap_Trace( &tr, eyePos, NULL, NULL, targetEye, ent->s.number, MASK_SHOT );
      if ( tr.fraction < 1.0f && tr.entityNum != other->s.number )
        continue;

      closestDist = d;
      bestTarget = other;
      *targetDist = d;
      VectorSubtract( targetEye, eyePos, aimDir );
    }
  }

  // 2. If no enemy player found, search for enemy base/combat structures
  if ( !bestTarget && strategy == BOT_TEAM_ATTACK ) {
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
          VectorAdd( other->r.absmin, other->r.absmax, targetEye );
          VectorScale( targetEye, 0.5f, targetEye );

          trap_Trace( &tr, eyePos, NULL, NULL, targetEye, ent->s.number, MASK_SHOT );
          if ( tr.fraction < 1.0f && tr.entityNum != other->s.number )
            continue;

          closestDist = d;
          bestTarget = other;
          *targetDist = d;
          VectorSubtract( targetEye, eyePos, aimDir );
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

// After restoring the core and spawn capacity, leave enough build points
// for a replacement spawn. The final placement checks the actual BP zone.
static qboolean Bot_CanPlan( gentity_t *ent, buildable_t type, int available ) {
  return available >= BG_Buildable( type )->buildPoints &&
         G_CheckBuildSelection( ent, type ) == MN_NONE;
}

static buildable_t Bot_BuildPlan( gentity_t *ent ) {
  int count[BA_NUM_BUILDABLES] = { 0 };
  team_t team = ent->client->pers.teamSelection;
  int i, available;

  for ( i = MAX_CLIENTS; i < level.num_entities; i++ ) {
    gentity_t *b = &g_entities[i];
    if ( b->inuse && b->s.eType == ET_BUILDABLE && b->buildableTeam == team &&
         b->health > 0 && b->s.modelindex > BA_NONE && b->s.modelindex < BA_NUM_BUILDABLES ) {
      // Allow the end-of-frame BP tally to catch up with other builders.
      if ( b->buildTime == level.time )
        return BA_NONE;
      count[b->s.modelindex]++;
    }
  }

  available = G_GetBuildPoints( ent->client->ps.origin, team );
  if ( team == TEAM_ALIENS ) {
    if ( !count[BA_A_OVERMIND] )
      return BA_A_OVERMIND;
    if ( !G_Overmind() )
      return BA_NONE;
    if ( count[BA_A_SPAWN] < 2 && Bot_CanPlan( ent, BA_A_SPAWN, available ) )
      return BA_A_SPAWN;
    available -= BG_Buildable( BA_A_SPAWN )->buildPoints;
    if ( count[BA_A_ACIDTUBE] < 2 && Bot_CanPlan( ent, BA_A_ACIDTUBE, available ) )
      return BA_A_ACIDTUBE;
    if ( !count[BA_A_BOOSTER] && Bot_CanPlan( ent, BA_A_BOOSTER, available ) )
      return BA_A_BOOSTER;
    if ( !count[BA_A_BARRICADE] && Bot_CanPlan( ent, BA_A_BARRICADE, available ) )
      return BA_A_BARRICADE;
    if ( count[BA_A_ACIDTUBE] == 2 && Bot_CanPlan( ent, BA_A_ACIDTUBE, available ) )
      return BA_A_ACIDTUBE;
  } else {
    if ( !count[BA_H_REACTOR] )
      return BA_H_REACTOR;
    if ( !G_Reactor() )
      return BA_NONE;
    if ( !G_IsPowered( ent->client->ps.origin ) && !count[BA_H_REPEATER] &&
         Bot_CanPlan( ent, BA_H_REPEATER, level.humanBuildPoints - BG_Buildable( BA_H_SPAWN )->buildPoints ) )
      return BA_H_REPEATER;
    if ( count[BA_H_SPAWN] < 2 && Bot_CanPlan( ent, BA_H_SPAWN, available ) )
      return BA_H_SPAWN;
    available -= BG_Buildable( BA_H_SPAWN )->buildPoints;
    if ( !count[BA_H_ARMOURY] && Bot_CanPlan( ent, BA_H_ARMOURY, available ) )
      return BA_H_ARMOURY;
    if ( !count[BA_H_MEDISTAT] && Bot_CanPlan( ent, BA_H_MEDISTAT, available ) )
      return BA_H_MEDISTAT;
    if ( count[BA_H_MGTURRET] < 2 && Bot_CanPlan( ent, BA_H_MGTURRET, available ) )
      return BA_H_MGTURRET;
  }
  return BA_NONE;
}

// CheckCkitRepair in ClientThink_real owns the trace, health and repair
// delay. Only aim the kit and approach a visible damaged structure here.
static qboolean Bot_AimRepair( gentity_t *ent, usercmd_t *cmd ) {
  vec3_t eye, angles;
  float nearest = 320.0f;
  int i;
  qboolean found = qfalse;

  BG_GetClientViewOrigin( &ent->client->ps, eye );
  for ( i = MAX_CLIENTS; i < level.num_entities; i++ ) {
    gentity_t *b = &g_entities[i];
    vec3_t center, dir;
    float dist;
    trace_t tr;
    if ( !b->inuse || b->s.eType != ET_BUILDABLE || b->buildableTeam != TEAM_HUMANS ||
         !b->spawned || b->deconstruct || b->health <= 0 ||
         b->health >= BG_Buildable( b->s.modelindex )->health )
      continue;

    VectorAdd( b->r.absmin, b->r.absmax, center );
    VectorScale( center, 0.5f, center );
    VectorSubtract( center, eye, dir );
    dist = VectorLength( dir );
    if ( dist >= nearest )
      continue;
    trap_Trace( &tr, eye, NULL, NULL, center, ent->s.number, MASK_PLAYERSOLID );
    if ( tr.entityNum != i )
      continue;
    nearest = dist;
    found = qtrue;
    vectoangles( dir, angles );
    Bot_SetCmdAngles( cmd, ent->client, angles );
    cmd->forwardmove = dist * tr.fraction > 90.0f ? 96 : 0;
  }
  return found;
}

// Count builders actually in play with the right tool when a rebuild is
// attempted. Bots still waiting for a spawn cannot compete for this site.
static int Bot_ActiveBuilders( buildable_t plan ) {
  const buildableAttributes_t *buildable = BG_Buildable( plan );
  int i, count = 0;
  for ( i = 0; i < level.maxclients; i++ ) {
    gentity_t *ent = &g_entities[i];
    gclient_t *cl = ent->client;
    if ( ent->inuse && ( ent->r.svFlags & SVF_BOT ) && cl && cl->pers.builderBot &&
         cl->pers.connected == CON_CONNECTED && cl->pers.teamSelection == buildable->team &&
         cl->sess.spectatorState == SPECTATOR_NOT && cl->ps.pm_type == PM_NORMAL &&
         cl->ps.stats[STAT_HEALTH] > 0 && ( buildable->buildWeapon & ( 1 << cl->ps.weapon ) ) )
      count++;
  }
  return count;
}

static void Bot_BuilderThink( gentity_t *ent, usercmd_t *cmd ) {
  gclient_t *client = ent->client;
  playerState_t *ps = &client->ps;
  buildable_t plan;
  vec3_t angles, origin, normal;
  int distance;

  VectorSet( angles, 0, ps->viewangles[YAW], 0 );
  Bot_SetCmdAngles( cmd, client, angles );
  ps->stats[STAT_BUILDABLE] = BA_NONE;
  if ( ps->pm_type != PM_NORMAL || level.intermissiontime )
    return;

  // Walk off the spawn before stopping to place anything.
  if ( level.time - client->respawnTime < 550 || level.time < client->builderMoveUntil ) {
    cmd->forwardmove = 96;
    return;
  }
  if ( ps->stats[STAT_MISC] > 0 || ps->weaponTime > 0 || level.time < client->nextBuildCheck )
    return;

  client->nextBuildCheck = level.time + 250;
  if ( ps->weapon == WP_ABUILD && level.time >= client->lastUpgradeCheckTime + 1000 &&
       BG_ClassAllowedInStage( PCL_ALIEN_BUILDER0_UPG, g_alienStage.integer ) ) {
    client->lastUpgradeCheckTime = level.time;
    if ( G_TryEvolveClass( ent, PCL_ALIEN_BUILDER0_UPG ) )
      return;
  }
  plan = Bot_BuildPlan( ent );
  if ( ps->weapon == WP_HBUILD && plan != BA_H_REACTOR && Bot_AimRepair( ent, cmd ) ) {
    client->nextBuildCheck = level.time;
    return;
  }
  if ( plan == BA_NONE || G_CheckBuildSelection( ent, plan ) != MN_NONE ||
       ps->groundEntityNum == ENTITYNUM_NONE || VectorLengthSquared( ps->velocity ) > 1.0f )
    return;

  // Preflight on the current aim. Only accept empty sites, never consume
  // marked structures. Normal weapon fire checks the placement again and
  // applies build time and build point rules.
  distance = (int)BG_Class( ps->stats[STAT_CLASS] )->buildDist;
  if ( G_CanBuild( ent, plan, distance, origin, normal ) == IBE_NONE &&
       !level.numBuildablesForRemoval &&
       ( client->pers.teamSelection != TEAM_HUMANS || plan == BA_H_REACTOR ||
         plan == BA_H_SPAWN || plan == BA_H_REPEATER ||
         G_GetBuildPoints( origin, TEAM_HUMANS ) >= BG_Buildable( plan )->buildPoints +
                                                     BG_Buildable( BA_H_SPAWN )->buildPoints ) ) {
    if ( g_debugBots.integer && ( plan == BA_A_OVERMIND || plan == BA_H_REACTOR ) )
      G_Printf( "BotRebuild: %s objective=%s activeBuilders=%d\n", client->pers.netname,
                BG_Buildable( plan )->name, Bot_ActiveBuilders( plan ) );
    ps->stats[STAT_BUILDABLE] = plan | SB_VALID_TOGGLEBIT;
    cmd->buttons |= BUTTON_ATTACK;
    client->buildTurns = 0;
    return;
  }

  // Check eight headings before stepping to another site near the base.
  angles[YAW] += 45.0f;
  if ( ++client->buildTurns >= 8 ) {
    gentity_t *core = client->pers.teamSelection == TEAM_ALIENS ? G_Overmind() : G_Reactor();
    client->buildTurns = 0;
    if ( core && Distance( core->r.currentOrigin, ps->origin ) > 280.0f ) {
      vec3_t dir;
      VectorSubtract( core->r.currentOrigin, ps->origin, dir );
      angles[YAW] = vectoyaw( dir );
    } else {
      angles[YAW] += 135.0f;
    }
    client->builderMoveUntil = level.time + 450;
  }
  Bot_SetCmdAngles( cmd, client, angles );
}

// Auto-generated waypoint graphs can have disconnected base areas. In a
// gap, steer towards the shared goal with a short, collision-tested detour.
static qboolean Bot_SteerAroundObstacle( gentity_t *ent, const vec3_t goal, vec3_t target ) {
  static const float offsets[] = { 0, 45, -45, 90, -90 };
  vec3_t dir, angles, mins;
  float yaw;
  int i;

  VectorSubtract( goal, ent->client->ps.origin, dir );
  dir[2] = 0;
  if ( VectorLengthSquared( dir ) < 64.0f * 64.0f )
    return qfalse;
  yaw = vectoyaw( dir );
  VectorCopy( ent->r.mins, mins );
  mins[2] += 18.0f; // Ignore ledges within the step height in bg_local.h.
  for ( i = 0; i < (int)ARRAY_LEN( offsets ); i++ ) {
    trace_t tr;
    float turn = ent->s.number & 1 ? offsets[i] : -offsets[i];
    VectorSet( angles, 0, yaw + turn, 0 );
    AngleVectors( angles, dir, NULL, NULL );
    VectorMA( ent->client->ps.origin, 64.0f, dir, target );
    trap_Trace( &tr, ent->client->ps.origin, mins, ent->r.maxs, target, ent->s.number, MASK_PLAYERSOLID );
    if ( tr.fraction >= 1.0f && !tr.startsolid && !tr.allsolid )
      return qtrue;
  }
  return qfalse;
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
  gentity_t *home;
  botTeamMode_t strategy;
  float targetDist = 999999.0f;
  team_t team;
  vec3_t moveTarget, aimDir;
  qboolean hasMoveTarget = qfalse;
  int clientNum, previousGuardTarget;

  client = ent->client;
  if ( !client || client->pers.connected != CON_CONNECTED ) {
    return;
  }

  clientNum = (int)( ent - g_entities );
  previousGuardTarget = client->guardTarget;
  client->guardTarget = 0;
  team = client->pers.teamSelection;

  // Handle team assignment
  if ( team == TEAM_NONE ) {
    G_ChangeTeam( ent, TEAM_HUMANS );
    return;
  }

  // Handle spawn queue entry while spectating/locked
  if ( client->sess.spectatorState != SPECTATOR_NOT ) {
    if ( team == TEAM_ALIENS && !G_SearchSpawnQueue( &level.alienSpawnQueue, clientNum ) ) {
      class_t spawnClass = client->pers.builderBot ? PCL_ALIEN_BUILDER0 : PCL_ALIEN_LEVEL0;
      if ( BG_ClassIsAllowed( spawnClass ) &&
           BG_ClassAllowedInStage( spawnClass, g_alienStage.integer ) ) {
        if ( G_PushSpawnQueue( &level.alienSpawnQueue, clientNum ) ) {
          client->pers.classSelection = spawnClass;
          client->ps.stats[ STAT_CLASS ] = spawnClass;
        }
      }
    } else if ( team == TEAM_HUMANS && !G_SearchSpawnQueue( &level.humanSpawnQueue, clientNum ) ) {
      weapon_t spawnItem = client->pers.builderBot ? WP_HBUILD : WP_MACHINEGUN;
      if ( BG_WeaponIsAllowed( spawnItem ) ) {
        if ( G_PushSpawnQueue( &level.humanSpawnQueue, clientNum ) ) {
          client->pers.humanItemSelection = spawnItem;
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

  if ( client->pers.builderBot ) {
    Bot_BuilderThink( ent, &cmd );
    client->pers.cmd = cmd;
    ClientThink_real( ent );
    return;
  }

  home = team == TEAM_ALIENS ? G_Overmind() : G_Reactor();
  strategy = Bot_Strategy( team, home );
  if ( !home && strategy != BOT_TEAM_ATTACK )
    home = Bot_GuardSpawn( team, client->ps.origin );
  target = Bot_FindTarget( ent, strategy, home, &targetDist, aimDir );

  // Determine state (scale flee threshold so 25 HP Dretches do not flee at full health)
  if ( client->ps.stats[ STAT_MAX_HEALTH ] > 30 &&
       client->ps.stats[ STAT_HEALTH ] * 4 <= client->ps.stats[ STAT_MAX_HEALTH ] ) {
    client->botState = BOT_STATE_FLEEING;
  } else if ( target && team == TEAM_ALIENS && targetDist > 250.0f ) {
    client->botState = BOT_STATE_PURSUING;
  } else if ( target ) {
    client->botState = BOT_STATE_ATTACKING;
  } else if ( team == TEAM_HUMANS && strategy == BOT_TEAM_ATTACK &&
              level.botPlans[team].order == BOT_TEAM_AUTO && Bot_NeedsHumanShop( ent ) ) {
    if ( G_BuildableRange( client->ps.origin, 100, BA_H_ARMOURY ) ) {
      Bot_TryHumanShopping( ent );
      client->botState = BOT_STATE_ROAMING;
    } else {
      client->botState = BOT_STATE_SHOPPING;
    }
  } else {
    client->botState = BOT_STATE_ROAMING;
  }

  // Alien class evolution when not actively fighting or fleeing
  if ( team == TEAM_ALIENS && strategy == BOT_TEAM_ATTACK && client->botState == BOT_STATE_ROAMING ) {
    if ( Bot_TryAlienProgression( ent ) ) {
      return;
    }
  }

  // Combat Execution (Attacking state)
  if ( client->botState == BOT_STATE_ATTACKING && target ) {
    vec3_t angles;
    class_t currentClass = client->pers.classSelection;

    // Use the same eye-to-target ray that passed the visibility trace.
    vectoangles( aimDir, angles );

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
    // Close on a visible target or navigate to the team's shared objective.
    int goalNode = -1;
    gentity_t *armoury = NULL;
    qboolean returnHome = strategy != BOT_TEAM_ATTACK || client->botState == BOT_STATE_FLEEING;
    qboolean hold = qfalse;

    if ( client->botState == BOT_STATE_PURSUING && target ) {
      VectorCopy( target->r.currentOrigin, moveTarget );
      hasMoveTarget = qtrue;
    }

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

    if ( returnHome && home && !armoury && !hasMoveTarget ) {
      float distance = Distance( client->ps.origin, home->r.currentOrigin );
      if ( distance < 600.0f ) {
        trace_t tr;
        vec3_t eye, center;
        BG_GetClientViewOrigin( &client->ps, eye );
        VectorAdd( home->r.absmin, home->r.absmax, center );
        VectorScale( center, 0.5f, center );
        trap_Trace( &tr, eye, NULL, NULL, center, ent->s.number, MASK_SOLID );
        if ( tr.fraction >= 1.0f || tr.entityNum == home->s.number ) {
          // Leave the spawn before holding position and scanning for threats.
          qboolean atSpawn = home->s.modelindex == BA_A_SPAWN || home->s.modelindex == BA_H_SPAWN;
          hold = distance < 220.0f && ( !atSpawn || distance >= 96.0f ) &&
                 level.time - client->respawnTime >= 800 &&
                 client->ps.groundEntityNum == ENTITYNUM_WORLD;
          if ( atSpawn && distance < 96.0f ) {
            vec3_t away;
            VectorSubtract( client->ps.origin, home->r.currentOrigin, away );
            away[2] = 0;
            if ( !VectorNormalize( away ) )
              VectorSet( away, 1, 0, 0 );
            VectorMA( client->ps.origin, 128.0f, away, moveTarget );
          } else {
            VectorCopy( home->r.currentOrigin, moveTarget );
          }
          hasMoveTarget = qtrue;
        }
      }
      if ( !hasMoveTarget )
        goalNode = NAV_FindNearestWaypoint( home->r.currentOrigin, 400.0f, 0, 0 );
    }

    if ( !hasMoveTarget ) {
      if ( goalNode < 0 && g_navGraph.numWaypoints > 0 ) {
        team_t destination = returnHome ? team : ( team == TEAM_HUMANS ? TEAM_ALIENS : TEAM_HUMANS );
        int baseFlag = destination == TEAM_HUMANS ? WPF_HUMAN_BASE : WPF_ALIEN_BASE;
        goalNode = NAV_FindNearestWaypoint( home ? home->r.currentOrigin : vec3_origin, 0.0f, baseFlag, 0 );
        if ( goalNode < 0 && !returnHome )
          goalNode = ( level.time / 10000 ) % g_navGraph.numWaypoints;
      }

      // Discard the previous order's path even if the new goal is unreachable.
      if ( client->currentGoalNode != goalNode ) {
        client->currentGoalNode = goalNode;
        client->pathLength = 0;
        client->lastPathRecalcTime = level.time - 2000;
      }
      if ( goalNode >= 0 && level.time >= client->lastPathRecalcTime + 2000 ) {
        int startNode = NAV_FindNearestWaypoint( ent->r.currentOrigin, 400.0f, 0, 0 );
        client->lastPathRecalcTime = level.time;
        if ( startNode >= 0 ) {
          client->pathLength = NAV_FindPath( startNode, goalNode, team, client->currentPath, NAV_PATH_MAX_NODES );
          client->pathIndex = 0;
        }
      }

      // Follow path waypoints.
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
      } else if ( goalNode >= 0 && !armoury ) {
        hasMoveTarget = Bot_SteerAroundObstacle( ent, g_navGraph.waypoints[goalNode].origin, moveTarget );
      }
    }

    if ( client->botState == BOT_STATE_SHOPPING && armoury &&
         ( !hasMoveTarget || client->pathLength <= 1 || client->pathIndex >= client->pathLength ) ) {
      VectorCopy( armoury->r.currentOrigin, moveTarget );
      hasMoveTarget = qtrue;
    }

    // Steer towards moveTarget
    if ( hold ) {
      vec3_t angles;
      client->guardTarget = g_debugBots.integer ? home->s.number : 0;
      if ( client->guardTarget && previousGuardTarget != client->guardTarget ) {
        G_Printf( "BotGuard: %s team=%ss objective=%s distance=%d\n", client->pers.netname,
                  BG_TeamName( team ), BG_Buildable( home->s.modelindex )->name,
                  (int)Distance( client->ps.origin, home->r.currentOrigin ) );
      }
      VectorSet( angles, 0.0f, client->ps.viewangles[YAW] + 2.0f, 0.0f );
      Bot_SetCmdAngles( &cmd, client, angles );
    } else if ( hasMoveTarget ) {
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

    // A defender scanning its post is intentionally stationary.
    if ( !hold && Distance( ent->r.currentOrigin, client->lastOrigin ) < 5.0f ) {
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
  int free_slots = 0;
  int firstSlot;

  Bot_CheckCoreRecovery( TEAM_ALIENS );
  Bot_CheckCoreRecovery( TEAM_HUMANS );

  if ( level.time < level.nextBotAdjustment )
    return;

  // Mirror SV_BotAllocateClient. Never fill private slots or the listen host's place.
  firstSlot = (int)Com_Clamp( 0, level.maxclients, trap_Cvar_VariableIntegerValue( "sv_privateClients" ) );
  if ( !g_dedicated.integer )
    firstSlot++;

  if ( needed_bots < 0 )
    needed_bots = 0;

  // Count active bots and team totals
  for ( i = 0; i < level.maxclients; i++ ) {
    gentity_t *ent = &g_entities[i];
    if ( i >= firstSlot && !ent->inuse &&
         level.clients[i].pers.connected == CON_DISCONNECTED )
      free_slots++;
    if ( ent->inuse && ent->client ) {
      if ( ( ent->r.svFlags & SVF_BOT ) && !ent->client->pers.manualBot ) {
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
  // Connect/disconnect broadcasts share real clients' reliable command queues.
  // Limit each burst, including the settling frames during map_restart.
  if ( current_bots < needed_bots ) {
    int to_spawn = needed_bots - current_bots;
    if ( to_spawn > 2 )
      to_spawn = 2;
    level.nextBotAdjustment = level.time + 300;
    if ( to_spawn > free_slots )
      to_spawn = free_slots;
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
      if ( !Bot_Spawn( name, team ) ) {
        // The server can still be holding a disconnected client's slot.
        level.nextBotAdjustment = level.time + 5000;
        break;
      }
    }
  }
  // Remove bots if we have too many
  else if ( current_bots > needed_bots ) {
    int to_remove = current_bots - needed_bots;
    if ( to_remove > 2 )
      to_remove = 2;
    level.nextBotAdjustment = level.time + 300;
    for ( i = level.maxclients - 1; i >= 0; i-- ) {
      gentity_t *ent = &g_entities[i];
      if ( ent->inuse && ent->client && ( ent->r.svFlags & SVF_BOT ) && !ent->client->pers.manualBot ) {
        Bot_Remove( i );
        to_remove--;
        if ( to_remove <= 0 ) {
          break;
        }
      }
    }
  }
}
