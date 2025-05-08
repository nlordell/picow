pico-8 cartridge // http://www.pico-8.com
version 42
__lua__
-- pico-w boot
-- by @nlordell

carts={}
sel,pos,boxart=1,0,-1

function _init()
	local cs={}
	for f in all(ls()) do
		local x=sub(f,-8)
		local d=sub(f,-1)
		if x==".p8.png" then
			local n=sub(f,1,-9)
			cs[n]=f
		elseif x==".p8.rom" then
			local n=sub(f,1,-9)
			cs[n]=f
		elseif d=="/" then
			local n=sub(f,1,-2)
			for s in all(ls(f)) do
				if s=="main.p8.png"
				or s=="main.p8.rom" then
					cs[n]=f..s
					break
				end
			end
		end
	end

	--debug
	cs={
		["api"]="demos/api.p8",
		["collide"]="demos/collide.p8",
		["bounce"]="demos/bounce.p8",
		["wander"]="demos/wander.p8",
		["waves"]="demos/waves.p8",
		["drippy"]="demos/drippy.p8",
		["dots3d"]="demos/dots3d.p8",
		["hello"]="demos/hello.p8",
		["cast"]="demos/cast.p8",
		["jelpi"]="demos/jelpi.p8",
		["automata"]="demos/automata.p8",
		["sort"]="demos/sort.p8",
		["celeste"]="demos/celeste.p8.png",
	}
	--]]

	carts={}
	for n,f in pairs(cs) do
		local i=nil
		for j,c in ipairs(carts) do
			if c.n>n then
				i=j
				break
			end
		end
		local s=sub(f,-4)==".png"
			and 1 or 2
		add(carts,{n=n,f=f,s=s},i)
	end
	add(carts,
		{n="refresh",f=nil,s=0})
	loadboxart()
end

function _update()
	if btnp(❎) or btnp(🅾️) then
		local c=carts[sel]
		if c.f==nil then
			_init()
		else
			load(c.f,"back to pico-w")
		end
	end

	if(btnp(⬆️)) sel-=1
	if(btnp(⬇️)) sel+=1
	sel=((sel-1)%#carts)+1
	loadboxart()

	local t=mid(sel-3,0,
		max(0,#carts-6))*7
	pos=mid(pos,t,pos+0.375*(t-pos)
		+(t>pos and 0.125 or -0.125))
end

function loadboxart()
	local c=carts[sel]
	local b=c.s==1 and c.f or nil
	if b~=boxart then
		boxart=b
		printh("picow:boxart%"..
			(b or ""))
	end
end

function _draw()
	color()
	cls()
	rectfill(10,82,117,128,1)
	clip(12,83,104,44)
	local y=84-pos
	for i,c in ipairs(carts) do
		y=drawcart(i,c,y)
	end
end

function drawcart(i,c,y)
	local s=sel==i
	local bg=c.s==0 and 6 or 14
	local fg=s and 1 or 7
	if(s) rectfill(12,y,115,y+6,bg)
	local x=s and 13 or 14
	--todo: scroll text?
	spr(c.s,x,y+1)
	print(c.n,24,y+1,fg)
	return y+7
end
__gfx__
00800000699960006666600000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000
097f0000699960006ddd600000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000
a777e000666660006666600000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000
0b7d0000677760006dd6600000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000
00c00000666600006666000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000
