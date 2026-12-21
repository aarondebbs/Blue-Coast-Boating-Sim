# Play Blue Coast with a friend

## Part A: make the game package (host only, once)

You need the project built and the level set up first: SETUP.md steps 1–7.

1. Close the Unreal Editor.
2. Double-click **Package.bat** in the project folder.
3. Wait. The first time takes 20–90 minutes while it compiles shaders, so leave it running.
4. When it says **DONE**, a window opens with **BlueCoast.exe**.
5. Test it yourself first: double-click **BlueCoast.exe**, choose **Free Roam**, and drive around for a minute.
6. Right-click the **Windows** folder and choose **Send to > Compressed (zipped) folder**.
   Send the zip to your friend with Google Drive, WeTransfer or similar. It is a few GB.

Your friend does **not** need Unreal or Visual Studio. They unzip the file and run **BlueCoast.exe**.
If Windows says "Windows protected your PC", they click **More info > Run anyway**.
That warning appears because the game isn't signed, which is normal for home-made games.

**Important:** you and your friend must run the **same package**. If you change anything and package
again, send the new zip.

## Part B: connect (choose ONE way)

### Option 1: free virtual LAN (easiest, no router setup)

Use **Radmin VPN**, **ZeroTier** or **Tailscale**, all free. Radmin VPN is the simplest:

1. Both of you install **Radmin VPN** from radmin-vpn.com.
2. The host clicks **Network > Create network**, picks a name and password, and tells the friend.
3. The friend clicks **Network > Join network** and enters the same name and password.
4. Radmin shows the host's IP address next to their PC name, something like **26.x.x.x**. Use that IP below.

### Option 2: port forwarding

1. On the host's router, forward **UDP port 7777** to the host PC's local IP.
   Router pages differ; search "port forward" plus your router model.
2. The host finds their public IP by searching "what is my ip". The friend uses that IP below.

## Part C: play

1. **Host:** open BlueCoast.exe and go to **Host Multiplayer Server**. Pick the weather, wind, waves, time,
   start port and boat collisions, then press **Start**. When Windows Firewall asks, tick **both** Private
   and Public networks and click **Allow**.
2. **Friend:** open BlueCoast.exe, go to **Join Server**, type the host's IP (Radmin or public), and press **Join**.
3. Each of you sets up your own boat in the **Garage**: in the main menu, or press **Esc** in game.
   The other player sees your build.

## If something goes wrong

| Problem | Fix |
|---|---|
| Friend stuck on loading, then back to the menu | Firewall: on the host, allow BlueCoast in Windows Defender Firewall on Public **and** Private networks. With port forwarding, double-check UDP 7777. |
| "Version mismatch" or an instant disconnect | You're running different packages. Both use the same zip. |
| Boats are boxes or there's no engine sound | The setup script wasn't run before packaging (SETUP.md step 7). Run it, then package again. |
| Low FPS | Settings > Graphics: lower the quality. Ray tracing needs an RTX 2060 / RX 6000 or newer. |
| Anything else | Send Claude the log: `Windows\BlueCoast\Saved\Logs\BlueCoast.log` |
