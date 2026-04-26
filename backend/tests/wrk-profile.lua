-- wrk-profile.lua
-- 用于测试获取用户信息API的压力测试脚本
-- 需要提供有效的token

-- 全局token变量（需要手动设置）
token = nil

-- 初始化（每个线程执行一次）
-- 在实际使用中，需要先获取token
function init(args)
   -- 这里可以尝试自动登录获取token（但wrk的Lua限制较大）
   -- 建议：手动获取token后通过命令行参数传入，或使用环境变量
   local env_token = os.getenv("TEST_TOKEN")
   if env_token then
      token = env_token
   end
   
   -- 如果没有token，尝试使用默认测试账户登录获取
   -- 注意：这需要wrk支持http.request，但标准wrk不支持
   -- 所以推荐使用shell脚本先获取token，然后通过环境变量传入
end

-- 每个请求执行前调用
function request()
   if not token then
      -- 如果没有token，返回错误请求或跳过
      print("警告: 未设置token，请先设置TEST_TOKEN环境变量")
      return wrk.format("GET", "/api/user/profile")
   end
   
   -- 返回带token的请求
   return wrk.format("GET", "/api/user/profile", 
      {
         ["Authorization"] = "Bearer " .. token,
         ["Content-Type"] = "application/json"
      })
end

-- 响应处理
function response(status, headers, body)
   if status == 401 then
      print("Token过期或无效: " .. status)
      -- Token过期，可能需要重新获取（但wrk不支持）
   elseif status ~= 200 then
      print("获取用户信息失败: " .. status .. " - " .. body)
   end
end


