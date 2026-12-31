# Prefabs and variants

A **prefab** is an entity with its components and everything under it, saved as a `.prefab` file and placed as many times as you like. Each placed copy is an **instance**: it keeps its own data, so a scene loads without the prefab file, but it also remembers which prefab it came from.

## Making and using prefabs

- Right-click an entity in the Scene panel and choose **Save as prefab**. The file goes in `assets/prefabs/`, and the entity becomes an instance of it.
- Drag a `.prefab` from the Files panel into the viewport, or right-click it and choose **Place in scene**.
- From Lua: `Prefab.spawn("assets/prefabs/crate.prefab", vector3(1, 0, 2))`.

## Overrides

Change anything on an instance and that field is an **override**: the instance keeps its value when the prefab changes, while every field you did not touch follows the prefab. You can also add children and components to an instance, or remove components; those stay.

In the Inspector, an instance shows **Apply to prefab** (this instance becomes the prefab, and the other instances follow, keeping their own overrides) and **Revert** (drop the instance's overrides and go back to the prefab).

## Variants

A **variant** is a prefab based on another prefab: a red lamp that is the lamp with a different tint, a heavy crate that is the crate with more mass, a goblin archer that is the goblin with a bow. The variant stores only how it differs. When the base changes, the variant follows, except where it overrides.

- **Create a variant**: right-click a `.prefab` in the Files panel and choose **Create variant**. Place it, change what you want, and press **Apply to prefab** to store the overrides.
- **Turn an instance into a variant**: right-click an instance in the Scene panel and choose **Save as prefab variant**. Its changes become the new variant's overrides, and the entity becomes an instance of the variant.
- A variant can have variants (up to 8 deep). Its Inspector shows "Variant of ...".
- When you Apply a change to a base prefab, instances of its variants in the open scene are updated too.

Variants are resolved when they are loaded, so everything that uses prefabs (instances, `Prefab.spawn`, the content registry, the tile grid, exports) works with them unchanged. If a variant's base file is missing, the engine logs an error and loads the variant as it was last saved.

### The file

A variant is an ordinary `.prefab` with one extra key:

```json
{
  "format": 1,
  "variant": { "of": "guid:...", "base": { "format": 1, "entities": [ ... ] } },
  "entities": [ ... ]
}
```

`entities` is the variant's own data, and `variant.base` is the base prefab as it was when the variant was last saved: comparing the two is how the engine knows which fields you changed.
