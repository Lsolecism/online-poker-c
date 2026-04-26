<script setup>
import { onMounted } from 'vue'
import LoginPage from './pages/login-page.vue'
import RegisterPage from './pages/register-page.vue'
import HomePage from './pages/home-page.vue'
import ProfilePage from './pages/profile-page.vue'
import FriendPage from './pages/friend-page.vue'
import LobbyPage from './pages/lobby-page.vue'
import RoomPage from './pages/room-page.vue'
import GamePage from './pages/game-page.vue'
import TopNavBar from './components/TopNavBar.vue'
import { useRouterStore } from './stores/routerStore'

const routerStore = useRouterStore()

// 处理导航栏导航事件
const handleNavigate = (page) => {
  if (page === 'login') {
    routerStore.switchToLogin()
  } else if (page === 'profile') {
    routerStore.switchToProfile()
  } else if (page === 'friend') {
    routerStore.switchToFriend()
  } else if (page === 'lobby') {
    routerStore.switchToLobby()
  }
}

// 监听登录成功事件（从 login-page 发出）
const handleLoginSuccess = async () => {
  console.log('========== 登录成功，重新初始化路由状态 ==========')
  // 登录成功后，重新初始化路由状态，以便恢复游戏状态（如果有未完成的游戏）
  await routerStore.init()
  console.log('✓ 路由状态已恢复')
  
  // 如果初始化后仍在登录页，则跳转到大厅
  if (routerStore.currentPage === 'login' || routerStore.currentPage === 'register') {
    console.log('→ 登录成功后跳转到大厅')
    routerStore.switchToLobby()
  }
}

// 监听从 home-page 发出的显示个人中心事件
const handleShowProfile = () => {
  routerStore.switchToProfile()
}

// 监听从 home-page 发出的显示好友页面事件
const handleShowFriend = () => {
  routerStore.switchToFriend()
}

// 监听从 profile-page 发出的返回主页事件
const handleBackToHome = () => {
  routerStore.switchToLobby()
}

// 监听从 profile-page 发出的 token 过期事件
const handleTokenExpired = () => {
  routerStore.handleTokenExpired()
}

// 监听从 friend-page 发出的返回主页事件
const handleFriendBackToHome = () => {
  routerStore.switchToLobby()
}

// 监听从 friend-page 发出的 token 过期事件
const handleFriendTokenExpired = () => {
  routerStore.handleTokenExpired()
}

// 监听从 lobby-page 发出的返回主页事件
const handleLobbyBackToHome = () => {
  routerStore.switchToLobby()
}

// 监听从 lobby-page 发出的 token 过期事件
const handleLobbyTokenExpired = () => {
  routerStore.handleTokenExpired()
}

// 监听从 lobby-page 发出的进入房间事件
const handleEnterRoom = (roomId) => {
  routerStore.enterRoom(roomId)
}

// 监听从 room-page 发出的离开房间事件
const handleLeaveRoom = () => {
  routerStore.leaveRoom()
}

// 监听从 room-page 发出的 token 过期事件
const handleRoomTokenExpired = () => {
  routerStore.handleTokenExpired()
}

// 监听从 room-page 发出的开始游戏事件
const handleStartGame = (roomId) => {
  routerStore.startGame(roomId)
}

// 监听从 game-page 发出的离开游戏事件
const handleLeaveGame = () => {
  routerStore.leaveGame()
}

// 监听从 game-page 发出的返回房间事件
const handleBackToRoom = () => {
  console.log('handleBackToRoom 被调用, currentRoomId:', routerStore.currentRoomId)
  // 直接使用 enterRoom 方法，保留房间ID并切换到房间页面
  if (routerStore.currentRoomId) {
    routerStore.enterRoom(routerStore.currentRoomId)
  } else {
    console.warn('没有房间ID，跳转到大厅')
    routerStore.leaveGame()
  }
}

// 监听从 game-page 发出的 token 过期事件
const handleGameTokenExpired = () => {
  routerStore.handleTokenExpired()
}

// 组件挂载时初始化路由状态
onMounted(async () => {
  await routerStore.init()
})
</script>

<template>
  <div id="app">
    <!-- 固定顶部导航栏（登录后显示） -->
    <TopNavBar 
      v-if="routerStore.showNavBar"
      @navigate="handleNavigate"
    />
    
    <!-- 登录页面 -->
    <LoginPage 
      v-if="routerStore.currentPage === 'login'"
      @switch-to-register="routerStore.switchToRegister"
      @login-success="handleLoginSuccess"
    />
    
    <!-- 注册页面 -->
    <RegisterPage 
      v-else-if="routerStore.currentPage === 'register'"
      @switch-to-login="routerStore.switchToLogin"
    />
    
    <!-- 主页（保留，但不再使用） -->
    <HomePage 
      v-else-if="routerStore.currentPage === 'home'"
      @show-profile="handleShowProfile"
      @show-friend="handleShowFriend"
      @show-lobby="routerStore.switchToLobby"
    />
    
    <!-- 个人中心页面 -->
    <ProfilePage 
      v-else-if="routerStore.currentPage === 'profile'"
      @back-to-home="handleBackToHome"
      @token-expired="handleTokenExpired"
    />
    
    <!-- 好友管理页面 -->
    <FriendPage 
      v-else-if="routerStore.currentPage === 'friend'"
      @back-to-home="handleFriendBackToHome"
      @token-expired="handleFriendTokenExpired"
      @enter-room="handleEnterRoom"
    />
    
    <!-- 游戏大厅页面 -->
    <LobbyPage 
      v-else-if="routerStore.currentPage === 'lobby'"
      @back-to-home="handleLobbyBackToHome"
      @token-expired="handleLobbyTokenExpired"
      @enter-room="handleEnterRoom"
    />
    
    <!-- 房间页面 -->
    <RoomPage 
      v-else-if="routerStore.currentPage === 'room' && routerStore.currentRoomId"
      :room-id="routerStore.currentRoomId"
      @leave-room="handleLeaveRoom"
      @token-expired="handleRoomTokenExpired"
      @start-game="handleStartGame"
    />
    
    <!-- 游戏页面 -->
    <GamePage 
      v-else-if="routerStore.currentPage === 'game' && routerStore.currentRoomId"
      :room-id="routerStore.currentRoomId"
      @leave-game="handleLeaveGame"
      @back-to-room="handleBackToRoom"
      @token-expired="handleGameTokenExpired"
    />
  </div>
</template>

<style>
* {
  margin: 0;
  padding: 0;
  box-sizing: border-box;
}

body {
  font-family: -apple-system, BlinkMacSystemFont, 'Segoe UI', Roboto, 'Helvetica Neue', Arial, sans-serif;
  -webkit-font-smoothing: antialiased;
  -moz-osx-font-smoothing: grayscale;
}

#app {
  min-height: 100vh;
}
</style>
