import { defineStore } from 'pinia'
import { getProfile } from '../utils/api.js'

export const useUserStore = defineStore('user', {
  state: () => ({
    userInfo: null,
    loading: false,
    error: null
  }),

  getters: {
    isAuthenticated: (state) => {
      return state.userInfo !== null
    },

    userName: (state) => {
      return state.userInfo?.name || '未知用户'
    },

    userMoney: (state) => {
      return state.userInfo?.money || 0
    }
  },

  actions: {
    async loadUserInfo() {
      this.loading = true
      this.error = null
      try {
        const data = await getProfile()
        this.userInfo = data
        return data
      } catch (err) {
        this.error = err
        throw err
      } finally {
        this.loading = false
      }
    },

    clearUserInfo() {
      this.userInfo = null
      this.error = null
    }
  }
})






