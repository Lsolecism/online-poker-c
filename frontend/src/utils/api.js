// API 工具函数
// 根据 hostname 动态选择后端地址
const API_BASE_URL = window.location.hostname === 'localhost' 
    ? 'http://localhost:8080' 
    : 'http://118.31.55.158:8080'

// 生成 WebSocket URL
export function getWebSocketUrl(roomId) {
  const wsBaseUrl = window.location.hostname === 'localhost'
    ? 'ws://localhost:8080'
    : 'ws://118.31.55.158:8080'
  return `${wsBaseUrl}/ws?room_id=${roomId}`
}

// Token 管理
export const tokenManager = {
  // 保存 token
  setToken(token) {
    if (token) {
      localStorage.setItem('auth_token', token)
    } else {
      localStorage.removeItem('auth_token')
    }
  },

  // 获取 token
  getToken() {
    return localStorage.getItem('auth_token')
  },

  // 清除 token
  clearToken() {
    localStorage.removeItem('auth_token')
  },

  // 检查是否有 token
  hasToken() {
    return !!this.getToken()
  }
}

// 通用 API 请求函数
export async function apiRequest(url, options = {}) {
  const token = tokenManager.getToken()
  
  // 设置默认 headers
  const headers = {
    'Content-Type': 'application/json',
    ...options.headers
  }

  // 如果有 token，添加到 Authorization header
  if (token) {
    headers['Authorization'] = `Bearer ${token}`
  }

  try {
    const response = await fetch(`${API_BASE_URL}${url}`, {
      ...options,
      headers
    })

    // 检查响应头中是否有新 token（自动刷新）
    // 注意：由于 CORS 限制，需要服务器在 Access-Control-Expose-Headers 中暴露这些头部
    try {
      const newToken = response.headers.get('X-New-Token')
      if (newToken) {
        tokenManager.setToken(newToken)
        console.log('Token 已自动刷新')
      }
    } catch (e) {
      // 如果无法读取头部（可能是 CORS 限制），忽略错误
      console.debug('无法读取响应头:', e)
    }

    // 解析响应
    const contentType = response.headers.get('content-type')
    let data = null
    
    if (contentType && contentType.includes('application/json')) {
      data = await response.json()
    } else {
      data = await response.text()
    }

    // 如果响应不成功，抛出错误
    if (!response.ok) {
      const error = new Error(data.message || response.statusText)
      error.status = response.status
      error.data = data
      throw error
    }

    return { data, response }
  } catch (error) {
    // 如果是 401 未授权，清除 token
    if (error.status === 401) {
      tokenManager.clearToken()
    }
    throw error
  }
}

// 用户注册
export async function register(name, email, password) {
  const { data } = await apiRequest('/api/user/register', {
    method: 'POST',
    body: JSON.stringify({ name, email, password })
  })
  return data
}

// 用户登录
export async function login(email, password) {
  const { data, response } = await apiRequest('/api/user/login', {
    method: 'POST',
    body: JSON.stringify({ email, password })
  })
  
  // 保存 token
  if (data.token) {
    tokenManager.setToken(data.token)
  }
  
  return data
}

// 用户登出
export async function logout() {
  try {
    // 尝试调用后端登出接口
    await apiRequest('/api/user/logout', {
      method: 'POST'
    })
  } catch (error) {
    // 即使后端登出失败，也清除本地 token
    console.warn('登出请求失败，但已清除本地 token:', error)
  } finally {
    // 无论后端是否成功，都清除本地 token
    tokenManager.clearToken()
  }
}

// 获取用户信息
export async function getProfile() {
  const { data } = await apiRequest('/api/user/profile', {
    method: 'GET'
  })
  return data
}

// 更新用户信息
export async function updateProfile(profileData) {
  const { data } = await apiRequest('/api/user/profile', {
    method: 'POST',
    body: JSON.stringify(profileData)
  })
  return data
}

// 修改密码
export async function changePassword(oldPassword, newPassword) {
  const { data } = await apiRequest('/api/user/password', {
    method: 'POST',
    body: JSON.stringify({ old_password: oldPassword, new_password: newPassword })
  })
  return data
}

// ==================== 好友相关 API ====================

// 获取好友列表
export async function getFriendList() {
  const { data } = await apiRequest('/api/friend/list', {
    method: 'GET'
  })
  return data
}

// 搜索用户（通过UID）
export async function searchUser(uid) {
  const { data } = await apiRequest('/api/friend/search', {
    method: 'POST',
    body: JSON.stringify({ uid })
  })
  return data
}

// 发送好友请求
export async function sendFriendRequest(uid2) {
  const { data } = await apiRequest('/api/friend/request', {
    method: 'POST',
    body: JSON.stringify({ uid2 })
  })
  return data
}

// 接受好友请求
export async function acceptFriendRequest(uid2) {
  const { data } = await apiRequest('/api/friend/accept', {
    method: 'POST',
    body: JSON.stringify({ uid2 })
  })
  return data
}

// 拒绝好友请求
export async function rejectFriendRequest(uid2) {
  const { data } = await apiRequest('/api/friend/reject', {
    method: 'POST',
    body: JSON.stringify({ uid2 })
  })
  return data
}

// 删除好友
export async function removeFriend(uid2) {
  const { data } = await apiRequest('/api/friend/remove', {
    method: 'POST',
    body: JSON.stringify({ uid2 })
  })
  return data
}

// 更新好友备注
export async function updateFriendRemark(friendId, remark) {
  console.log('更新好友备注:', friendId, remark)
  const { data } = await apiRequest('/api/friend/update', {
    method: 'POST',
    body: JSON.stringify({ friend_id: friendId, remark })
  })
  return data
}

// 发送好友消息
export async function sendFriendMessage(uid2, message) {
  console.log('发送好友消息:', uid2, message)
  const { data } = await apiRequest('/api/friend/chat', {
    method: 'POST',
    body: JSON.stringify({ uid2, message })
  })
  return data
}

// 获取聊天历史
export async function getChatHistory(uid2, startIndex = 0) {
  const { data } = await apiRequest('/api/friend/chat/history', {
    method: 'POST',
    body: JSON.stringify({ uid2, start_index: startIndex })
  })
  return data
}

// 房间相关API
export async function getRoomList(page = 1) {
  // 使用POST请求，因为GET请求不应该有body，而后端支持从请求体读取page参数
  const { data } = await apiRequest('/api/lobby/rooms', {
    method: 'POST',
    body: JSON.stringify({ page })
  })
  return data
}

export async function createRoom(name, isPrivate = false) {
  const { data } = await apiRequest('/api/lobby/create', {
    method: 'POST',
    body: JSON.stringify({ name, is_private: isPrivate })
  })
  return data
}

// 创建测试房间（自动添加3个玩家，设置测试牌，自动开始游戏）
export async function createTestRoom() {
  const { data } = await apiRequest('/api/lobby/create_test', {
    method: 'POST',
    body: JSON.stringify({})
  })
  return data
}

export async function searchRoomByName(name) {
  const { data } = await apiRequest('/api/room/search', {
    method: 'POST',
    body: JSON.stringify({ name })
  })
  return data
}

export async function searchRoomByCount(count) {
  const { data } = await apiRequest('/api/room/search', {
    method: 'POST',
    body: JSON.stringify({ count })
  })
  return data
}

// 获取房间信息
export async function getRoomInfo(roomId) {
  const { data } = await apiRequest('/api/room/info', {
    method: 'POST',
    body: JSON.stringify({ room_id: roomId })
  })
  return data
}

// 加入房间
export async function joinRoom(roomId) {
  const { data } = await apiRequest('/api/room/join', {
    method: 'POST',
    body: JSON.stringify({ room_id: roomId })
  })
  return data
}

// 离开房间
export async function leaveRoom(roomId) {
  const { data } = await apiRequest('/api/room/leave', {
    method: 'POST',
    body: JSON.stringify({ room_id: roomId })
  })
  return data
}

// 设置准备状态
export async function setPlayerReady(roomId, ready) {
  const { data } = await apiRequest('/api/room/ready', {
    method: 'POST',
    body: JSON.stringify({ room_id: roomId, ready })
  })
  return data
}

// 邀请好友加入房间
export async function inviteFriendToRoom(roomId, friendId) {
  const { data } = await apiRequest('/api/room/invite', {
    method: 'POST',
    body: JSON.stringify({ room_id: roomId, friend_id: friendId })
  })
  return data
}

// 接受房间邀请
export async function acceptRoomInvite(roomId) {
  const { data } = await apiRequest('/api/room/accept', {
    method: 'POST',
    body: JSON.stringify({ room_id: roomId })
  })
  return data
}

// 发送房间消息
export async function sendRoomMessage(roomId, message) {
  const { data } = await apiRequest('/api/room/chat', {
    method: 'POST',
    body: JSON.stringify({ room_id: roomId, message })
  })
  return data
}

// 获取房间消息
export async function getRoomMessages(roomId, sinceTimestamp = 0) {
  const { data } = await apiRequest('/api/room/messages', {
    method: 'POST',
    body: JSON.stringify({ 
      room_id: roomId, 
      since: sinceTimestamp 
    })
  })
  return data
}

// 开始游戏（仅房主）
export async function startGame(roomId) {
  const { data } = await apiRequest('/api/room/start', {
    method: 'POST',
    body: JSON.stringify({ room_id: roomId })
  })
  return data
}

