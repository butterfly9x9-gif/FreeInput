# Controller protocol references

FreeInput's portable translators are independently integrated and altered implementations. SDL is **not linked, loaded or required at runtime**. The HID declaration/report serializer belongs to `mapper_input_portable`, which depends only on shared contracts. Reference licenses are retained alongside this file and copied into release packages.

## Wire-format references

- [SDL](https://github.com/libsdl-org/SDL/tree/7a56d55a540cb777d155f11bd14768894d4aae01), commit `7a56d55a540cb777d155f11bd14768894d4aae01`, zlib license. Files `src/joystick/hidapi/SDL_hidapi_flydigi.c`, `.h`, `SDL_hidapi_gamesir.c`, and `src/joystick/usb_ids.h`. Sources of model identifiers, request/reply framing, controls and nominal sensor scales. Our translations replace SDL event delivery with standard HID reports, use source-arrival estimated timestamps instead of invented fixed sensor ticks, bound reply waits, restrict initialization writes, and use one selected physical collection rather than a global same-VID/PID output search. This is an altered implementation, not original SDL software.
- [OpenController](https://github.com/Brunovncs/OpenController/blob/b7a697887acc29b062788b1d0326eea66c062f2e/crates/open-controller-core/src/flydigi.rs), commit `b7a697887acc29b062788b1d0326eea66c062f2e`, MIT. Apex 2 control layout: wheel bytes 23/24, digital triggers, extra buttons, receiver interface. **The guessed air-mouse-to-angular-rate scale is not adopted.**
- [ExtendInput](https://github.com/Nielk1/ExtendInput/blob/258e8b6d5746ca89f022f7ec9121fa20c18498fa/ExtendInput/ExtendInput/Controller/Flydigi/FlydigiController.cs), commit `258e8b6d5746ca89f022f7ec9121fa20c18498fa`, MIT. Legacy receiver identifiers including `04B4:2410`, old receiver model-query limitations, and the temporary wheel split request. Stored-controller-profile writes and native input-page disable commands are not implemented.

Raw source snapshots for investigation are under the ignored `build/controller-family-research` directory; this manifest pins the original sources without making those investigation files build dependencies.

## Validation boundary

Model-specific fixtures and standard-HID roundtrips are distinct from hardware validation. Legacy receivers without a model reply use numbered wire channels. Preserve both analog and digital trigger channels when present; display labels never change field types or ranges. Private captures and action-by-action records are archived outside this source tree.
