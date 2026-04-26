-- wrk-rooms.lua
-- 用于测试获取房间列表API的压力测试脚本
-- 注意：此API可能需要token，根据实际情况调整

-- 全局token变量
token = nil

-- 初始化
function init(args)
   local env_token = os.getenv("TEST_TOKEN")
   if env_token then
      token = env_token
   end
end

-- 每个请求执行前调用
function request()
   -- 构建请求体（分页参数）
   local page = math.random(1, 10)  -- 随机选择1-10页
   local body = string.format('{"page":%d}', page)
   
   -- 构建请求头
   local headers = {
      ["Content-Type"] = "application/json"
   }
   
   -- 如果有token，添加到请求头
   if token then
      headers["Authorization"] = "Bearer " .. token
   end
   
   -- 返回POST请求
   return wrk.format("POST", "/api/lobby/rooms", headers, body)
end

-- 响应处理
function response(status, headers, body)
   if status ~= 200 then
      print("获取房间列表失败: " .. status .. " - " .. body)
   end
end


