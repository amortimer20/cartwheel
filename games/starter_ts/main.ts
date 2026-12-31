// Move with the arrow keys or WASD. Collect the coin, then press R to reset.
background("navy");

class Player extends Component {
  speed = 1;

  update() {
    const p = this.object;
    if (button("left")) p.x -= this.speed;
    if (button("right")) p.x += this.speed;
    if (button("up")) p.y -= this.speed;
    if (button("down")) p.y += this.speed;
  }

  onCollide(other: GameObject) {
    if (other.tag === "coin") {
      playSound("assets/coin.wav");
      other.destroy();
    }
  }
}

// Positions mark the top-left corner. Right and down are positive.
const coin = new GameObject(216, 112, "coin");
coin.add(Sprite, { image: "assets/coin.png" });
coin.add(Collider, { w: 16, h: 16 });

const player = new GameObject(152, 112);
player.add(Sprite, { image: "assets/player.png" });
player.add(Collider, { w: 16, h: 16 });
player.add(Player, { speed: 2 });
