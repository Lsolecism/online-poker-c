import { defineStore } from 'pinia'

export const useGameStore = defineStore('game', {
  state: () => ({
    room: null,
    handCards: [],
    gameState: null,
    selectedCards: [],
    bottomCards: [], // 3张底牌（所有玩家可见）
    landlordUid: null, // 地主 UID
    playersInfo: {},
    playerMoneys: {}, // 每个玩家的金币 {uid: money}
    lastPlayedCards: [], // 上次出的牌
    lastPlayedUid: null, // 上次出牌的玩家UID
    playerCardCounts: {}, // 每个玩家的剩余手牌数 {uid: count}
    ws: null,
    connected: false,
    connecting: false,
    // 叫地主阶段状态
    callLandlordPhase: {
      active: false,              // 是否在叫地主阶段
      currentPlayerUid: null,     // 当前操作的玩家UID
      currentPlayerIndex: -1,      // 当前操作的玩家索引
      startPlayerIndex: -1,        // 起始玩家索引
      currentRound: 0,             // 当前轮次（1-4）
      currentScore: 0,             // 当前轮次对应的分数
      playerScores: [0, 0, 0],     // 三个玩家的分数
      remainingSeconds: 20,        // 剩余时间（秒）
      totalSeconds: 20             // 总时间（秒）
    },
    mustPlay: false,              // 当前玩家是否必须出牌（不能跳过）
    gameOver: null                // 游戏结束信息 {landlord_won, winner_uid, money_changes, ...}
  }),

  getters: {
    handCardsCount: (state) => {
      return state.handCards.length
    },

    selectedCardsCount: (state) => {
      return state.selectedCards.length
    }
  },

  actions: {
    setRoom(room) {
      this.room = room
      
      // 如果房间信息包含玩家名字，存储到 playersInfo
      if (room.player_ids && room.player_names) {
        room.player_ids.forEach((uid, index) => {
          if (room.player_names[index]) {
            this.playersInfo[uid] = { name: room.player_names[index] }
          }
        })
      }
    },

    setHandCards(cards) {
      this.handCards = cards || []
    },

    setBottomCards(cards) {
      this.bottomCards = cards || []
    },

    setLandlordUid(uid) {
      this.landlordUid = uid || null
    },

    setLastPlayedCards(cards, uid) {
      this.lastPlayedCards = cards || []
      this.lastPlayedUid = uid || null
    },

    setPlayerCardCount(uid, count) {
      if (uid) {
        this.playerCardCounts[uid] = count
      }
    },

    setGameState(state) {
      this.gameState = state
      
      // 如果包含玩家信息，更新玩家信息
      if (state.players) {
        state.players.forEach(player => {
          if (player.uid) {
            this.playersInfo[player.uid] = player
          }
        })
      }
    },

    toggleCard(index) {
      const cardIndex = this.selectedCards.indexOf(index)
      if (cardIndex > -1) {
        this.selectedCards.splice(cardIndex, 1)
      } else {
        this.selectedCards.push(index)
      }
    },

    clearSelectedCards() {
      this.selectedCards = []
    },

    removePlayedCards(indices) {
      // 从手牌中移除已出的牌（indices 应该按降序排列）
      indices.sort((a, b) => b - a).forEach(idx => {
        this.handCards.splice(idx, 1)
      })
      this.selectedCards = []
    },

    getPlayerInfo(position, userInfo) {
      if (!this.room || !userInfo) return null
      
      const currentIndex = this.room.player_ids.findIndex(id => id === userInfo.uid)
      if (currentIndex === -1) return null
      
      // position: 0=当前玩家(底部), 1=左上玩家, 2=右上玩家
      let playerIndex
      if (position === 0) {
        playerIndex = currentIndex
      } else if (position === 1) {
        playerIndex = (currentIndex + 1) % 3
      } else {
        playerIndex = (currentIndex + 2) % 3
      }
      
      const playerId = this.room.player_ids[playerIndex]
      // 优先使用存储的玩家信息，如果当前玩家则使用 userInfo.name，否则使用默认名称
      let playerName = this.playersInfo[playerId]?.name
      if (!playerName) {
        if (position === 0 && userInfo) {
          playerName = userInfo.name || '玩家'
        } else {
          // 尝试从房间信息中获取（如果有 player_names 字段）
          if (this.room.player_names && this.room.player_names[playerIndex]) {
            playerName = this.room.player_names[playerIndex]
          } else {
            playerName = `玩家${playerIndex + 1}`
          }
        }
      }
      
      return {
        uid: playerId,
        name: playerName,
        isCurrent: position === 0,
        position: position
      }
    },

    // 获取玩家的金币（如果已存储则返回，否则返回当前玩家的金币作为默认值）
    getPlayerMoney(uid, userInfo) {
      if (this.playerMoneys[uid] !== undefined) {
        return this.playerMoneys[uid]
      }
      // 如果是当前玩家，返回 userStore 中的金币
      if (userInfo && uid === userInfo.uid) {
        return userInfo.money || 0
      }
      // 否则返回 0 或 undefined
      return 0
    },

    setWebSocket(ws) {
      this.ws = ws
    },

    setConnected(connected) {
      this.connected = connected
    },

    setConnecting(connecting) {
      this.connecting = connecting
    },

    // 获取牌的点数（用于排序）
    getCardRank(cardNumber) {
      if (cardNumber === 53) {
        return 14 // 小王
      } else if (cardNumber === 54) {
        return 15 // 大王
      }
      // 1-52 的牌：每4张为一个点数
      // 1-4: A(1), 5-8: 2(2), 9-12: 3(3), ..., 49-52: K(13)
      const cardIndex = cardNumber - 1
      const rankIndex = Math.floor(cardIndex / 4)
      return rankIndex + 1 // A=1, 2=2, ..., K=13
    },

    // 排序手牌（从大到小）
    sortHandCards() {
      if (!this.handCards || this.handCards.length === 0) {
        return
      }
      
      // 保存当前选中的牌的索引对应的牌值和原始索引的映射
      const selectedCardMap = new Map()
      this.selectedCards.forEach(idx => {
        if (idx >= 0 && idx < this.handCards.length) {
          const cardValue = this.handCards[idx]
          if (!selectedCardMap.has(cardValue)) {
            selectedCardMap.set(cardValue, [])
          }
          selectedCardMap.get(cardValue).push({ originalIndex: idx, cardValue: cardValue })
        }
      })
      
      // 按点数从大到小排序
      this.handCards.sort((a, b) => {
        const rankA = this.getCardRank(a)
        const rankB = this.getCardRank(b)
        if (rankA !== rankB) {
          return rankB - rankA // 从大到小
        }
        // 同点数按牌号从大到小（花色）
        return b - a
      })
      
      // 重新计算选中牌的索引（考虑重复牌值的情况）
      const newSelectedCards = []
      const usedIndices = new Set() // 跟踪已使用的索引，避免重复
      
      // 对于每个选中的牌值，找到排序后对应的索引
      selectedCardMap.forEach((entries, cardValue) => {
        entries.forEach(entry => {
          // 从排序后的数组中找到对应的牌值，但跳过已使用的索引
          for (let i = 0; i < this.handCards.length; i++) {
            if (this.handCards[i] === cardValue && !usedIndices.has(i)) {
              newSelectedCards.push(i)
              usedIndices.add(i)
              break
            }
          }
        })
      })
      
      // 排序索引，保持顺序
      this.selectedCards = newSelectedCards.sort((a, b) => a - b)
    },

    // 设置叫地主阶段状态
    setCallLandlordPhase(phase) {
      this.callLandlordPhase = {
        ...this.callLandlordPhase,
        ...phase
      }
    },

    // 设置是否必须出牌（不能跳过）
    setMustPlay(mustPlay) {
      this.mustPlay = mustPlay || false
    },

    // 更新倒计时
    updateTimer(remainingSeconds) {
      this.callLandlordPhase.remainingSeconds = remainingSeconds
    },

    // 判断当前玩家是否是自己（需要传入当前用户信息）
    isMyTurn(userInfo) {
      if (!this.callLandlordPhase.active || !userInfo) {
        return false
      }
      return this.callLandlordPhase.currentPlayerUid === userInfo.uid
    },

    setGameOver(gameOver) {
      this.gameOver = gameOver
      
      // 更新每个玩家的金币
      if (gameOver.player_uids && gameOver.player_moneys) {
        gameOver.player_uids.forEach((uid, index) => {
          if (gameOver.player_moneys[index] !== undefined) {
            // 将字符串转换为数字
            const money = parseInt(gameOver.player_moneys[index]) || 0
            this.playerMoneys[uid] = money
          }
        })
      }
    },

    clearGameOver() {
      this.gameOver = null
    },

    reset() {
      this.room = null
      this.handCards = []
      this.gameState = null
      this.selectedCards = []
      this.bottomCards = []
      this.landlordUid = null
      this.playersInfo = {}
      this.playerMoneys = {}
      this.lastPlayedCards = []
      this.lastPlayedUid = null
      this.playerCardCounts = {}
      this.ws = null
      this.connected = false
      this.connecting = false
      this.mustPlay = false
      this.gameOver = null
      this.callLandlordPhase = {
        active: false,
        currentPlayerUid: null,
        currentPlayerIndex: -1,
        startPlayerIndex: -1,
        currentRound: 0,
        currentScore: 0,
        playerScores: [0, 0, 0],
        remainingSeconds: 20,
        totalSeconds: 20
      }
    }
  }
})

