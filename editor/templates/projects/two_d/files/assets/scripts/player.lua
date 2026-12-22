-- Walks the player in the XY plane. The Sprite on the same entity is drawn where its Transform
-- is; with y_sort on, it passes behind and in front of the trees.
local Player = {}

function Player.start(self)
    self.speed = 5                     -- world units (16 pixels of the art) a second
end

function Player.update(self, dt)
    local x, y = 0, 0
    if Input.KeyDown(Key.A) or Input.KeyDown(Key.LEFT) then x = x - 1 end
    if Input.KeyDown(Key.D) or Input.KeyDown(Key.RIGHT) then x = x + 1 end
    if Input.KeyDown(Key.S) or Input.KeyDown(Key.DOWN) then y = y - 1 end
    if Input.KeyDown(Key.W) or Input.KeyDown(Key.UP) then y = y + 1 end
    SpriteAnimator.Play(self.entity, (x == 0 and y == 0) and "idle" or "walk")
    if x == 0 and y == 0 then return end
    local speed = self.speed / math.sqrt(x * x + y * y)
    -- trees, water and anything else solid stop it, and it slides along them
    Physics2D.MoveAndSlide(self.entity, vector2(x * speed, y * speed), dt)
    if x ~= 0 then self.world:get(self.entity, "Sprite").flip_x = x < 0 end
end

return Player
