# Strata — The AI-native GIS

An AI-native fork of QGIS with a built-in assistant: chat with your maps, run multi-step geospatial agents, and query your entire workspace — right inside the desktop.

Use Strata with a managed **Strata Cloud** account, or keep your own provider credentials in **BYOK** mode.

## Open Source and Attribution

> Strata is an independent, unofficial fork based on QGIS. It is not endorsed by or affiliated with QGIS.ORG or the QGIS project.

Strata is released under the **GNU General Public License v2.0 or later** ([COPYING](COPYING)).
It is an unofficial fork of [QGIS](https://qgis.org) — upstream source code: [github.com/qgis/QGIS](https://github.com/qgis/QGIS).

[![🧪 QGIS tests](https://github.com/qgis/QGIS/actions/workflows/run-tests.yml/badge.svg)](https://github.com/qgis/QGIS/actions/workflows/run-tests.yml?query=branch%3Amaster+event%3Apush)
[![Docker Status](https://img.shields.io/docker/automated/qgis/qgis.svg)](https://hub.docker.com/r/qgis/qgis/tags)
[![Build Status](https://dev.azure.com/qgis/QGIS/_apis/build/status/qgis.QGIS?branchName=master)](https://dev.azure.com/qgis/QGIS/_build/latest?definitionId=1&branchName=master)
[![OpenSSF Scorecard](https://api.securityscorecards.dev/projects/github.com/qgis/QGIS/badge)](https://securityscorecards.dev/viewer/?uri=github.com/qgis/QGIS)
[![OpenSSF Best Practices](https://www.bestpractices.dev/projects/1581/badge)](https://www.bestpractices.dev/projects/1581)
[![🪟 MingW64 Windows 64bit Build](https://github.com/qgis/QGIS/actions/workflows/mingw64.yml/badge.svg)](https://github.com/qgis/QGIS/actions/workflows/mingw64.yml?query=branch%3Amaster+event%3Apush)
[![DOI](https://zenodo.org/badge/DOI/10.5281/zenodo.6139224.svg)](https://doi.org/10.5281/zenodo.6139224)

QGIS is a full-featured, user-friendly, free-and-open-source (FOSS) geographical information system (GIS) that runs on Unix platforms, Windows, and MacOS.

QGIS is part of the Open-Source Geospatial Foundation ([OSGeo](https://www.osgeo.org/)), offering a range of complementary open-source GIS software projects.

### Strata contributors

Commits on this fork:

- [fraSma](https://github.com/francemazzi)
- [Valerio Sota](https://github.com/valeriosota)

- [Download](#download)
- [Strata contributors](#strata-contributors)
- [Demo](#demo--see-it-in-action)
- [Strata Cloud](#strata-cloud-login-and-registration)
- [Configure AI](#configure-ai-on-first-launch)
- [Roadmap](strata_cursor_roadmap.md)
- [QGIS upstream](#qgis-upstream--original-documentation)

---

## Download

All packages are available from **[Releases](../../releases/latest)**.

| Platform | Download | What to do next |
|---|---|---|
| 🍎 **macOS** (Intel + Apple Silicon) | `*.dmg` | Signed and notarized universal build. Double-click → drag Strata to Applications. |
| 🪟 **Windows 10/11** (x64) | `*-win64.exe`, `*-win64.zip` | Authenticode-signed EXE installer and portable ZIP with verified bundled binaries. See release notes for field-test status. |
| 🐧 **Linux** (x86_64) | `*.AppImage` | `chmod +x Strata-*.AppImage` then double-click. No installation required. |

> Windows packages now include verified Authenticode signatures, including `OpenCL.dll` and the uninstaller. Sigstore bundles and SHA-256 checksums cover release artifacts; they do not replace Authenticode. Windows 11 Smart App Control field acceptance remains pending, and new files may still show SmartScreen reputation warnings. See the [1.4.13 evidence and remaining checks](docs/releases/strata-1.4.13.md) and [signing runbook](docs/releases/windows-signing.md).

### 🐧 AppImage on Linux

```
chmod +x Strata-*.AppImage
./Strata-*.AppImage
```

Works on Ubuntu 22.04+, Fedora 38+, Debian 12+, Arch, and any distro with `glibc >= 2.35` and FUSE installed.

---

## Demo — see it in action

> Full interactive demo also on the [landing page](https://francemazzi.github.io/strata/#demo).

### Agent mode

![Strata Agent mode — GIS map with AI panel running PyQGIS](docs/assets/demo-chat.png)

Ask in plain language: the assistant inspects active layers and CRS, runs PyQGIS code (`run_python`), and updates the map — e.g. building an external mask from a municipality boundary.

### Plan mode

![Strata Plan mode — structured plan with Accept plan and Reject](docs/assets/strata-plan-mode.png)

For multi-step work, switch to **Plan**: Strata outlines layers, fields, and symbology to create, then waits for **Accept plan** or **Reject / revise** before changing the project.

---

## Voluntary feedback

You can [download Strata](https://getstrata.org/scarica.html) without registering.
The [optional survey](https://getstrata.org/questionario.html) also works without
an account or email. You can save a local calendar reminder on the download page.

Desktop builds with **Help → Give feedback on Strata** include the same questions
offline. A single dismissible invitation is scheduled locally for the first
launch at least seven days later. The app keeps only the due date and then
replaces it with an off switch. Opening or dismissing the survey sends nothing.

Only **Send answers** submits the choices you reviewed and the channel (web
or desktop) to the Strata survey API, even when using a self-hosted AI backend.
The survey sends no project content, account token, device ID or activity log.
The server counts answers by week. Responses cannot establish unique users
or retention across downloads.

## Strata Cloud login and registration

Strata Cloud is the recommended setup when you want managed AI models, credit accounting, and account-level model preferences without handling provider API keys.

You can create and use a Strata Cloud account in two ways:

- **From the web app**: register at [app.getstrata.org/registrati](https://app.getstrata.org/registrati), then sign in at [app.getstrata.org](https://app.getstrata.org).
- **From Strata Desktop**: open **Strata Assistant → ⚙ settings → Account**, choose **Sign up** or **Log in**, and enter email + password.

Current account policy:

- Registration and login use email/password. Passwords must be at least 8 characters.
- If an email is already registered, use **Log in** instead of creating a second account.
- After a successful desktop login, Strata exchanges the web access token for a desktop session token and offers **Use in this chat** to explicitly select **Strata Cloud / Plan Account**.
- The web account area shows credit balance, usage history, and credit purchase options.
- Signing out from Strata Desktop removes the local desktop session token.

Credential and data policy:

- Strata Cloud desktop tokens use the system keychain. When it is unavailable, the user can retry or explicitly keep the token in memory for the current session. New credentials are never saved unencrypted in local settings.
- Cloud context sync is opt-in. Strata only uploads explicitly approved safe context, and blocks geometry, coordinates, WKT, and datasource URI payloads before upload.
- BYOK remains available for OpenAI, OpenRouter, Anthropic and Codex/ChatGPT if you prefer to use your own provider credentials.
- A local Ollama server can be used instead of a cloud provider. Prompts, project context and tool results then stay on your machine, as long as the configured server address is a local one.

---

## Configure AI on first launch

1. Open Strata.
2. Menu **View → Panels → Strata Assistant**.
3. Click the **⚙ settings** icon in the top-right corner of the panel.
4. In **Account**, log in or create a **Strata Cloud** account for managed models and credits.
5. If you prefer BYOK, configure a provider under the provider settings instead: OpenAI/OpenRouter/Anthropic API key, or **Codex/ChatGPT** login.
6. Close the dialog and try sending a message in the chat.

Provider credential options:
- **OpenAI**: [platform.openai.com/api-keys](https://platform.openai.com/api-keys)
- **OpenRouter**: [openrouter.ai/keys](https://openrouter.ai/keys)
- **Anthropic**: [console.anthropic.com/settings/keys](https://console.anthropic.com/settings/keys)
- **Codex/ChatGPT**: in the settings dialog, choose “Get Codex device code”, open the page shown, and complete sign-in. The Codex model uses `gpt-5.5`.
- **Ollama (local models)**: start Ollama yourself; Strata does not start it, install it or download models. While the server is running, the model menu of the chat shows an **Ollama (local)** section with the installed models that support tool calling (embedding models and chat models without tool support are left out). Pick one there, or under **Models & Providers → Ollama (local)**, where you can also set the context window requested from the server (`num_ctx`, 32768 tokens by default and never more than the model supports) and, under **Advanced endpoints**, the server address (default `http://127.0.0.1:11434`, or `OLLAMA_HOST` when set). No API key is involved. Local models are slower and less reliable at tool calling than the cloud ones: prefer the largest tool-capable model your machine can run.
- **Claude subscription**: under **Models & Providers → Claude**, choose **Claude subscription** and **Connect Claude subscription**. Sign-in is handled by the unmodified official Claude Code application (2.1.283 or later); install or locate it from the same panel if needed. Choose Sonnet, Opus, Haiku or an explicit model supported by your plan, then **Use in this chat**. The Strata account and active provider remain separate. An Anthropic API key is an explicit alternative and is billed separately from a Claude subscription.

New provider credentials are stored in the operating system keychain. If secure storage is unavailable, choose **Retry** or **Use only for this session**; session credentials are forgotten when Strata closes. Existing credentials are migrated only after the keychain copy has been written and read back successfully. A locked legacy vault is preserved and shown as **Protection incomplete** until migration succeeds. Chat and index encryption keys remain in the existing QGIS vault.

Provider selection remains explicit. **Configured** means credentials are available; **Connection verified** requires a successful response. Users of the old direct Claude OAuth connection must reconnect through the official Claude Code sign-in. Connecting a provider never changes the active provider automatically. Credentials are never sent to any server other than the provider or Strata Cloud endpoint you choose.


For desktop launches, always use one of the existing mode scripts rather than starting the binary directly:

```bash
# Starts and verifies the local strata-be service, then opens the SSD build.
./scripts/run-strata-dev.sh

# Opens the same desktop build against Cloud Run only. It never starts a local backend.
./scripts/run-strata-prod.sh
```

`run-strata-dev.sh` uses `http://localhost:3001`, starts `../strata-be` when necessary, and waits for `/health/ready`. `run-strata-prod.sh` uses `https://api.getstrata.org/ai/messages`. The scripts deliberately ignore an inherited `STRATA_PLAN_ENDPOINT`; set `STRATA_BACKEND_LOCAL` or `STRATA_BACKEND_PROD` only when deliberately targeting another environment. `STRATA_PLAN_TOKEN` remains available for supplying a desktop token during development.

### Strata Cloud endpoint defaults

The desktop app **always defaults to production** Strata Cloud:

`https://api.getstrata.org/ai/messages`

Localhost is used only when you launch via `run-strata-dev.sh` (which sets `STRATA_PLAN_ENDPOINT`). Stale `localhost` or `example.invalid` values saved in local settings are automatically reset to production on the next launch.

### Troubleshooting login / signup

| Symptom | Likely cause | Fix |
|---|---|---|
| **Connection refused** | Backend endpoint points to `localhost:3001` but no local `strata-be` is running | Use `run-strata-dev.sh`, or set **Advanced → Backend endpoint** to the production URL above |
| **Connection refused** (release app) | Leftover dev endpoint in local settings | Restart Strata (auto-reset) or set the production URL in Advanced |
| **Incorrect email or password** | Wrong credentials | Use **Log in** if the email is already registered |
| **HTTP 402** | Out of credits | Top up credits in the web account area |

---

## Roadmap

Product direction and release planning for Strata: [strata_cursor_roadmap.md](strata_cursor_roadmap.md).

Covers phased delivery (assistant MVP → Context Engine → GIS Tab → Agent v2 → workflows → vertical packs → enterprise), backlog priorities, and metrics. Cursor agents are configured to consult this document automatically.

---

## QGIS upstream — original documentation

<details>
<summary><strong>QGIS upstream documentation (Features, community, docs…)</strong></summary>

<!-- TOC generated with https://freelance-tech-writer.github.io/table-of-contents-generator/index.html -->

- [Features](#features)
  - [1. Flexible and powerful spatial data management](#1-flexible-and-powerful-spatial-data-management)
  - [2. Beautiful cartography](#2-beautiful-cartography)
  - [3. Advanced and robust geospatial analysis](#3-advanced-and-robust-geospatial-analysis)
  - [4. Powerful customization and extensibility](#4-powerful-customization-and-extensibility)
  - [5. QGIS Server](#5-qgis-server)
- [Under the hood](#under-the-hood)
  - [Versions and release cycle](#versions-and-release-cycle)
  - [Free and Open Source](#free-and-open-source)
- [Installing and using QGIS](#installing-and-using-qgis)
  - [Documentation](#documentation)
  - [Help and support channels](#help-and-support-channels)
- [Get involved with the community](#get-involved-with-the-community)

## Features

### 1. Flexible and powerful spatial data management

- Support for raster, vector, mesh, and point cloud data in a range of industry-standard formats
    - *Raster formats include*: GeoPackage, GeoTIFF, GRASS, ArcInfo binary and ASCII grids, ERDAS Imagine SDTS, WMS, WCS, PostgreSQL/PostGIS, and [other GDAL supported formats](https://gdal.org/drivers/raster/index.html).
    - *Vector formats include*: GeoPackage, ESRI shapefiles, GRASS, SpatiaLite, PostgreSQL/PostGIS, MSSQL, Oracle, WFS, Vector Tiles and [other OGR supported formats](https://www.gdal.org/ogr_formats.html).
    - *Mesh formats include*: NetCDF, GRIB, 2DM, and [other MDAL supported formats](https://github.com/lutraconsulting/MDAL#supported-formats).
    - *Point-cloud format*: LAS/LAZ and EPT datasets.
- Data abstraction framework, with local files, spatial databases (PostGIS, SpatiaLite, SQL Server, Oracle, SAP HANA), and web services (WMS, WCS, WFS, ArcGIS REST) all accessed through a unified data model and browser interface, and as flexible layers in user-created projects
- Spatial data creation via visual and numerical digitizing and editing, as well as georeferencing of raster and vector data
- On-the-fly reprojection between coordinate reference systems (CRS)
- Nominatim (OpenStreetMap) geocoder access
- Temporal support

*Example: Temporal animation*

![Example: Temporal animation](images/README-md/icebergs.gif "Temporal animation")

*Example: 3D map view*

![Example: 3D map view](https://docs.qgis.org/latest/en/_images/3dmapview.png "3D map view")

### 2. Beautiful cartography
- Large variety of rendering options in 2D and 3D
- Fine control over symbology, labeling, legends and additional graphical elements for beautifully rendered maps
- Respect for embedded styling in many spatial data sources (e.g. KML and TAB files, Mapbox-GL styled vector tiles)
- In particular, near-complete replication (and significant extension) of symbology options that are available in proprietary software by ESRI
- Advanced styling using data-defined overrides, blending modes, and draw effects
- 500+ built-in color ramps (cpt-city, ColorBrewer, etc.)
- Create and update maps with specified scale, extent, style, and decorations via saved layouts
- Generate multiple maps (and reports) automatically using QGIS Atlas and QGIS Reports
- Display and export elevation profile plots with flexible symbology
- Flexible output direct to printer, or as image (raster), PDF, or SVG for further customization
- On-the-fly rendering enhancements using geometry generators (e.g. create and style new geometries from existing features)
- Preview modes for inclusive map making (e.g. monochrome, color blindness)

*[Example: Map of Bogota, Colombia in the style of Starry Starry Night, by Andrés Felipe Lancheros Sánchez](https://flic.kr/p/2jFfGJP)*

![Map of Bogota, Colombia in the style of Starry Starry Night](https://live.staticflickr.com/65535/50327326323_3da28f0d86_b.jpg "Map of Bogota, Colombia in the style of Starry Starry Night")

For more maps created with QGIS, visit the following pages:
- [Amazing maps created using QGIS](https://qgis.org/project/overview/maps/)
  
![Amazing maps created using QGIS](images/README-md/qgis_org_map_gallery.webp "Amazing maps created using QGIS")

- [Map Gallery on QGIS Hub](https://maps.qgis.org/)

![Map Gallery on QGIS Hub](images/README-md/maps_qgis_org_map_gallery.webp "Map Gallery on QGIS Hub")

- [QGIS Map Showcase Flickr Group](https://www.flickr.com/groups/2244553@N22/pool/with/50355460063/).

![QGIS Map Showcase](images/README-md/qgis_map_showcase.png "QGIS Map Showcase")

### 3. Advanced and robust geospatial analysis
- Powerful processing framework with 200+ native processing algorithms
- Access to 1000+ processing algorithms via providers such as GDAL, SAGA, GRASS, OrfeoToolbox, as well as custom models and processing scripts
- Geospatial database engine (filters, joins, relations, forms, etc.), as close to datasource- and format-independent as possible
- Immediate visualization of geospatial query and geoprocessing results
- Model designer and batch processing

*Example: Travel isochrones*

![Example: Travel isochrones](images/README-md/network_analysis_2.png "Travel isochrones")

*Example: Model designer*

![Example: model designer](https://docs.qgis.org/latest/en/_images/models_model.png "Model designer")

### 4. Powerful customization and extensibility

- Fully customizable user experience, including user interface and application settings that cater to power-users and beginners alike
- Rich [expression engine](https://docs.qgis.org/testing/en/docs/user_manual/working_with_vector/expression.html) for maximum flexibility in visualization and processing
- Broad and varied [plugin ecosystem](https://plugins.qgis.org/) that includes data connectors, digitizing aids, advanced analysis and charting tools,
in-the-field data capture, conversion of ESRI style files, etc.
- Style manager for creating, storing, and managing styles
- [QGIS style hub](https://plugins.qgis.org/styles/) for easy sharing of styles
- Python and C++ API for standalone (headless) applications as well as in-application comprehensive scripting (PyQGIS)

*Example: Style manager*

![Example: Style manager](https://docs.qgis.org/latest/en/_images/stylemanager.png "Style Manager")

*Example: Plugins*

![Example: Plugins](images/README-md/plugins_1.png "Plugins")

<!-- Kill this one for now, since the example provided is Python2 not 3
Example: Python console

![Example: Python console](https://docs.qgis.org/latest/en/_images/python_console_editor.png "Python console")
-->

### 5. QGIS Server

Headless map server -- running on Linux, macOS, Windows, or in a docker container -- that shares the same code base as QGIS.

- Industry-standard protocols (WMS, WFS, WFS3/OGC API for Features and WCS) allow plug-n-play with any software stack
- Works with any web server (Apache, nginx, etc) or standalone
- All beautiful QGIS cartography is supported with best-in-class support for printing
- Fully customizable with Python scripting support

*Example: QGIS server WMS response*

![Example: QGIS Server response to a WMS request](https://docs.qgis.org/latest/en/_images/server_selection_parameter.png "QGIS Server response to a WMS request")

*Example: QGIS server WFS response*

![Example: QGIS Server response to a WFS Feature request](https://docs.qgis.org/latest/en/_images/server_wfs3_feature.png "QGIS Server response to a WFS Feature request")

## Under the hood

QGIS is developed using the [Qt toolkit](https://qt.io) and C++, since 2002, and has a pleasing, easy to use graphical
user interface with multilingual support. It is maintained by an active developer team and supported by vibrant
community of GIS professionals and enthusiasts as well as geospatial data publishers and end-users.

### Versions and release cycle

QGIS development and releases follow a [time based schedule/roadmap](https://www.qgis.org/en/site/getinvolved/development/roadmap.html). There are three main branches of QGIS that users can install. These are the **Long Term Release (LTR)** branch, the **Latest Release (LR)** branch, and the **Development (Nightly)** branch.

Every month, there is a **Point Release** that provides bug-fixes to the LTR and LR.

### Free and Open Source

QGIS is released under the GNU Public License (GPL) Version 2 or any later version.
Developing QGIS under this license means that you can (if you want to) inspect
and modify the source code and guarantees that you, our happy user will always
have access to a GIS program that is free of cost and can be freely
modified.

QGIS is part of the Open-Source Geospatial Foundation ([OSGeo](https://www.osgeo.org/)), offering a range of complementary open-source GIS software projects.

## Installing and using QGIS

Precompiled binaries for QGIS are available at [the QGIS.org download page](https://www.qgis.org/en/site/forusers/download.html).
Please follow the installation instructions carefully.

The [building guide](INSTALL.md) can be used to get started with building QGIS from source.

For installation of QGIS Server, see its [getting started documentation](https://docs.qgis.org/testing/en/docs/server_manual/getting_started.html).

### Documentation

A range of [documentation](https://qgis.org/resources/hub/#documentation) is available. This includes:

- [Training Manual](https://docs.qgis.org/latest/en/docs/training_manual/index.html)
- [QGIS User Guide](https://docs.qgis.org/latest/en/docs/user_manual/index.html)
- [QGIS Server Guide](https://docs.qgis.org/latest/en/docs/server_manual/index.html)
- [Visual Changelog](https://qgis.org/project/visual-changelogs/)
- [Documentation Guidelines](https://docs.qgis.org/latest/en/docs/documentation_guidelines/index.html)
- [QGIS Python (PyQGIS) Cookbook](https://docs.qgis.org/latest/en/docs/pyqgis_developer_cookbook/index.html)
- [QGIS Python (PyQGIS) API](https://qgis.org/pyqgis/)
- [QGIS C++ API](https://qgis.org/api/)
- [Developers Guide](https://docs.qgis.org/latest/en/docs/developers_guide/index.html)

### Help and support channels

There are several channels where you can find help and support for QGIS:

- Using the [QGIS community site](https://qgis.org)
- Joining the [qgis-users mailing list](https://lists.osgeo.org/mailman/listinfo/qgis-user)
- Chatting with other users real-time. *Please wait around for a response to your question as many folks on the channel are doing other things and it may take a while for them to notice your question. The following paths all take you to the same chat room:*
    - Using an IRC client and joining the
      [#qgis](https://web.libera.chat/?channels=#qgis) channel on irc.libera.chat.
    - Using a Matrix client and joining the [#qgis:osgeo.org](https://matrix.to/#/#qgis:osgeo.org) room.
 - At the [GIS stackexchange](https://gis.stackexchange.com/) or [r/QGIS reddit](https://www.reddit.com/r/QGIS/), which are not maintained by the QGIS team, but where the QGIS and broader GIS community provides lots of advice
- [Other support channels](https://qgis.org/resources/support/)

## Get involved with the community

[Contribution guidelines for this project](CONTRIBUTING.md)

</details>

### Claude subscription runtime

Claude Code owns authentication in a dedicated profile under Strata's profile directory. Strata does not collect, exchange, or read Claude subscription tokens. Legacy Strata-owned OAuth credentials are retired; Anthropic API keys remain intact. The CLI runs in restricted print mode with native tools disabled and only an authenticated, turn-scoped local Strata MCP server. GIS tools keep Strata's approval, verification, cancellation, and undo rules. CLI conversations are not persisted; the existing Strata history supplies context on each turn. No automatic switch to another billed provider occurs after errors. Model availability and usage limits are controlled by Anthropic and the user's plan.
