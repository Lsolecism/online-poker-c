import { defineStore } from 'pinia'
import { tokenManager } from '../utils/api.js'
import { getRoomInfo } from '../utils/api.js'

export const useRouterStore = defineStore('router', {
  state: () => {
    // 从 sessionStorage 恢复状态
    const getStoredPage = () => {
      if (typeof window !== 'undefined') {
        const stored = sessionStorage.getItem('currentPage')
        return stored || 'login'
      }
      return 'login'
    }

    const getStoredRoomId = () => {
      if (typeof window !== 'undefined') {
        // 首先尝试从 sessionStorage 读取
        const sessionStored = sessionStorage.getItem('currentRoomId')
        if (sessionStored) {
          const roomId = parseInt(sessionStored, 10)
          // 确保解析成功且是有效数字
          if (!isNaN(roomId) && roomId > 0) {
            return roomId
          }
        }
        // 如果 sessionStorage 中没有，尝试从 localStorage 恢复（用于浏览器关闭后恢复）
        const localStored = localStorage.getItem('lastRoomId')
        if (localStored) {
          const roomId = parseInt(localStored, 10)
          // 确保解析成功且是有效数字
          if (!isNaN(roomId) && roomId > 0) {
            console.log('→ [state初始化] 从 localStorage 恢复房间ID:', roomId)
            // 同时更新 sessionStorage，保持一致性
            sessionStorage.setItem('currentRoomId', localStored)
            return roomId
          }
        }
      }
      return null
    }

    return {
      currentPage: getStoredPage(), // 'login', 'register', 'home', 'profile', 'friend', 'lobby', 'room', 'game'
      currentRoomId: getStoredRoomId()
    }
  },

  getters: {
    isAuthenticated: () => {
      return tokenManager.hasToken()
    },

    showNavBar: (state) => {
      return state.currentPage !== 'login' && state.currentPage !== 'register' && state.currentPage !== 'game'
    }
  },

  actions: {
    // 保存状态到 sessionStorage
    saveState() {
      if (typeof window !== 'undefined') {
        sessionStorage.setItem('currentPage', this.currentPage)
        if (this.currentRoomId) {
          sessionStorage.setItem('currentRoomId', this.currentRoomId.toString())
          // 同时保存到 localStorage（用于浏览器关闭后恢复）
          localStorage.setItem('lastRoomId', this.currentRoomId.toString())
          console.log('→ 已保存房间ID到 localStorage:', this.currentRoomId)
        } else {
          sessionStorage.removeItem('currentRoomId')
          // 清除 localStorage 中的房间ID
          localStorage.removeItem('lastRoomId')
        }
      }
    },

    // 页面切换函数
    switchToLogin() {
      this.currentPage = 'login'
      this.currentRoomId = null
      this.saveState()
    },

    switchToRegister() {
      this.currentPage = 'register'
      this.saveState()
    },

    switchToHome() {
      if (this.isAuthenticated) {
        this.currentPage = 'home'
      } else {
        this.currentPage = 'login'
      }
      this.saveState()
    },

    switchToProfile() {
      if (!tokenManager.hasToken()) {
        this.currentPage = 'login'
        this.saveState()
        return
      }
      this.currentPage = 'profile'
      this.saveState()
    },

    switchToFriend() {
      if (!tokenManager.hasToken()) {
        this.currentPage = 'login'
        this.saveState()
        return
      }
      this.currentPage = 'friend'
      this.saveState()
    },

    switchToLobby() {
      if (!tokenManager.hasToken()) {
        this.currentPage = 'login'
        this.saveState()
        return
      }
      this.currentPage = 'lobby'
      this.currentRoomId = null
      this.saveState()
    },

    enterRoom(roomId) {
      this.currentRoomId = roomId
      this.currentPage = 'room'
      this.saveState()
    },

    leaveRoom() {
      this.currentRoomId = null
      this.currentPage = 'lobby'
      this.saveState()
      // 离开房间时清除 localStorage 中的房间ID
      if (typeof window !== 'undefined') {
        localStorage.removeItem('lastRoomId')
      }
    },

    startGame(roomId) {
      this.currentRoomId = roomId
      this.currentPage = 'game'
      this.saveState()
    },

    leaveGame() {
      this.currentRoomId = null
      this.currentPage = 'lobby'
      this.saveState()
      // 离开游戏时清除 localStorage 中的房间ID
      if (typeof window !== 'undefined') {
        localStorage.removeItem('lastRoomId')
      }
    },

    // 从游戏页面返回到房间页面（保留房间ID）
    backToRoom() {
      if (this.currentRoomId) {
        this.currentPage = 'room'
        this.saveState()
        console.log('✓ 已从游戏页面返回到房间页面，房间ID:', this.currentRoomId)
      } else {
        // 如果没有房间ID，则跳转到大厅
        console.warn('⚠ 没有房间ID，跳转到大厅')
        this.leaveGame()
      }
    },

    handleTokenExpired() {
      console.log('========== handleTokenExpired() 被调用 ==========')
      console.log('Token 过期，保留房间ID以便重新登录后恢复:', {
        currentRoomId: this.currentRoomId,
        currentPage: this.currentPage
      })
      // 不清空 currentRoomId，保留以便重新登录后恢复游戏状态
      // this.currentRoomId = null  // 注释掉，保留房间ID
      this.currentPage = 'login'
      this.saveState()
      console.log('✓ 已保存状态到 sessionStorage（保留房间ID）')
    },

    // 初始化：检查登录状态和恢复页面
    async init() {
      console.log('========== RouterStore.init() 开始 ==========')
      
      // 显示当前的存储状态（用于调试）
      if (typeof window !== 'undefined') {
        console.log('存储状态检查:', {
          sessionStorage_currentPage: sessionStorage.getItem('currentPage'),
          sessionStorage_currentRoomId: sessionStorage.getItem('currentRoomId'),
          localStorage_lastRoomId: localStorage.getItem('lastRoomId'),
          store_currentPage: this.currentPage,
          store_currentRoomId: this.currentRoomId
        })
      }
      
      // 注意：房间ID的恢复已经在 state() 函数中完成了（从 sessionStorage 或 localStorage）
      // 这里只需要检查并验证
      if (!this.currentRoomId && typeof window !== 'undefined') {
        const savedRoomId = localStorage.getItem('lastRoomId')
        if (savedRoomId) {
          const roomId = parseInt(savedRoomId, 10)
          if (!isNaN(roomId) && roomId > 0) {
            console.log('→ [init] 从 localStorage 恢复房间ID:', roomId)
            this.currentRoomId = roomId
            // 同时更新 sessionStorage
            sessionStorage.setItem('currentRoomId', savedRoomId)
          }
        }
      }
      
      console.log('恢复后的状态:', {
        currentPage: this.currentPage,
        currentRoomId: this.currentRoomId,
        isAuthenticated: this.isAuthenticated,
        hasToken: tokenManager.hasToken(),
        localStorageRoomId: typeof window !== 'undefined' ? localStorage.getItem('lastRoomId') : null
      })
      
      // 检查认证状态（直接调用 tokenManager，确保获取最新状态）
      const isAuth = tokenManager.hasToken()
      console.log('认证状态检查:', {
        isAuthenticated: this.isAuthenticated,
        tokenManagerHasToken: isAuth,
        currentPage: this.currentPage
      })
      
      if (isAuth) {
        console.log('✓ 用户已登录，继续处理路由恢复')
        
        // 如果当前页面是 login 或 register
        if (this.currentPage === 'login' || this.currentPage === 'register') {
          // 如果有房间ID，先检查房间状态，决定跳转到房间页面还是游戏页面
          if (this.currentRoomId && this.currentRoomId > 0) {
            console.log('→ 从登录/注册页恢复，有房间ID，检查房间状态:', this.currentRoomId)
            try {
              console.log('→ 调用 getRoomInfo API...')
              const roomInfo = await getRoomInfo(this.currentRoomId)
              console.log('✓ 获取房间信息成功:', {
                room_id: roomInfo?.room_id,
                is_started: roomInfo?.is_started,
                player_count: roomInfo?.player_count,
                player_ids: roomInfo?.player_ids
              })
              
              if (roomInfo && roomInfo.is_started) {
                // 游戏已开始，跳转到游戏页面
                console.log('→ 游戏已开始，跳转到游戏页面')
                this.currentPage = 'game'
                this.saveState()
                console.log('✓ 已保存状态到 sessionStorage: currentPage=game')
              } else {
                // 游戏未开始，跳转到房间页面
                console.log('→ 游戏未开始，跳转到房间页面')
                this.currentPage = 'room'
                this.saveState()
                console.log('✓ 已保存状态到 sessionStorage: currentPage=room')
              }
            } catch (err) {
              console.error('✗ 获取房间信息失败:', {
                error: err,
                status: err.status,
                message: err.message || err.data?.message,
                roomId: this.currentRoomId
              })
              // 如果获取房间信息失败，跳转到大厅
              if (err.status === 404 || err.status === 400) {
                console.warn('→ 房间不存在或已删除，跳转到大厅')
                this.currentPage = 'lobby'
                this.currentRoomId = null
                this.saveState()
                console.log('✓ 已保存状态到 sessionStorage')
              } else {
                // 网络错误，保留房间ID，跳转到大厅（用户可以稍后重试）
                console.warn('→ 网络错误，跳转到大厅（保留房间ID）')
                this.currentPage = 'lobby'
                this.saveState()
                console.log('✓ 已保存状态到 sessionStorage（保留房间ID）')
              }
            }
          } else {
            // 没有房间ID，跳转到大厅
            console.log('→ 从登录/注册页跳转到大厅（无房间ID）')
            this.currentPage = 'lobby'
            this.saveState()
            console.log('✓ 已保存状态到 sessionStorage')
          }
        }
        // 如果当前页面是 game 或 room，但 roomId 不存在或无效，则跳转到 lobby
        else if ((this.currentPage === 'game' || this.currentPage === 'room') && (!this.currentRoomId || this.currentRoomId <= 0)) {
          console.warn('⚠ 游戏/房间页面但 roomId 无效，跳转到大厅', { 
            currentPage: this.currentPage,
            currentRoomId: this.currentRoomId 
          })
          this.currentPage = 'lobby'
          this.currentRoomId = null
          this.saveState()
          console.log('✓ 已保存状态到 sessionStorage')
        }
        // 如果当前页面是 room 或 game，检查房间状态
        else if ((this.currentPage === 'room' || this.currentPage === 'game') && this.currentRoomId && this.currentRoomId > 0) {
          console.log('→ 检查房间状态:', {
            roomId: this.currentRoomId,
            currentPage: this.currentPage
          })
          try {
            console.log('→ 调用 getRoomInfo API...')
            const roomInfo = await getRoomInfo(this.currentRoomId)
            console.log('✓ 获取房间信息成功:', {
              room_id: roomInfo?.room_id,
              is_started: roomInfo?.is_started,
              player_count: roomInfo?.player_count,
              player_ids: roomInfo?.player_ids
            })
            
            if (roomInfo && roomInfo.is_started) {
              // 游戏已开始，确保跳转到游戏页面
              if (this.currentPage !== 'game') {
                console.log('→ 游戏已开始，从房间页面跳转到游戏页面')
                this.currentPage = 'game'
                this.saveState()
                console.log('✓ 已保存状态到 sessionStorage: currentPage=game')
              } else {
                console.log('✓ 游戏已开始，已在游戏页面，无需跳转')
              }
            } else {
              // 游戏未开始，如果当前在游戏页面，跳转到房间页面
              if (this.currentPage === 'game') {
                console.log('→ 游戏未开始，从游戏页面跳转到房间页面')
                this.currentPage = 'room'
                this.saveState()
                console.log('✓ 已保存状态到 sessionStorage: currentPage=room')
              } else {
                console.log('✓ 游戏未开始，保持在房间页面')
              }
            }
          } catch (err) {
            console.error('✗ 获取房间信息失败:', {
              error: err,
              status: err.status,
              message: err.message || err.data?.message,
              roomId: this.currentRoomId
            })
            // 如果获取房间信息失败（可能是房间不存在或已删除），跳转到大厅
            if (err.status === 404 || err.status === 400) {
              console.warn('→ 房间不存在或已删除，跳转到大厅')
              this.currentPage = 'lobby'
              this.currentRoomId = null
              this.saveState()
              console.log('✓ 已保存状态到 sessionStorage')
            }
          }
        }
        // 否则保持当前页面（从 sessionStorage 恢复的状态）
        else {
          console.log('✓ 保持当前页面:', { 
            currentPage: this.currentPage, 
            currentRoomId: this.currentRoomId 
          })
        }
      } else {
        // 未登录，跳转到登录页
        // 注意：不清空 currentRoomId，保留以便登录后恢复游戏状态
        console.log('✗ 用户未登录')
        console.log('保留房间ID以便登录后恢复:', {
          currentRoomId: this.currentRoomId,
          currentPage: this.currentPage
        })
        if (this.currentPage !== 'login' && this.currentPage !== 'register') {
          console.log('→ 跳转到登录页（保留房间ID）')
          this.currentPage = 'login'
          // 不清空 currentRoomId，保留在 sessionStorage 中
          // this.currentRoomId = null  // 注释掉，保留房间ID
          this.saveState()
          console.log('✓ 已保存状态到 sessionStorage（保留房间ID）')
        }
      }
      
      console.log('========== RouterStore.init() 完成 ==========')
      console.log('最终状态:', {
        currentPage: this.currentPage,
        currentRoomId: this.currentRoomId
      })
    }
  }
})


