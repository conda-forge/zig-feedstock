About zig-feedstock
===================

Feedstock license: [BSD-3-Clause](https://github.com/conda-forge/zig-feedstock/blob/main/LICENSE.txt)

Home: https://ziglang.org/

Package license: MIT AND Apache-2.0 WITH LLVM-exception AND Apache-2.0 AND LGPL-2.1-or-later AND BSD-2-Clause AND BSD-3-Clause AND ZPL-2.1 AND LicenseRef-Public-Domain AND 0BSD AND Unicode-3.0

Summary: Zig is a general-purpose programming language and toolchain for maintaining robust, optimal, and reusable software.

Development: https://github.com/ziglang/zig

Documentation: https://ziglang.org/documentation/0.18.0/

Zig is a general-purpose programming language and toolchain for maintaining robust, optimal, and reusable software.
Robust: Behavior is correct even for edge cases such as out of memory.
Optimal: Write programs the best way they can behave and perform.
Reusable: The same code works in many environments which have different constraints.
Maintainable: Precisely communicate intent to the compiler and other programmers.
  The language imposes a low overhead to reading code and is resilient to changing requirements and environments.

Current build status
====================


<table><tr>
    <td>GitHub Actions</td>
    <td>
      <a href="https://github.com/conda-forge/zig-feedstock/actions/workflows/conda-build.yml">
        <img src="https://github.com/conda-forge/zig-feedstock/actions/workflows/conda-build.yml/badge.svg?event=push&branch=main">
      </a>
    </td>
  </tr>
    
  <tr>
    <td>Azure</td>
    <td>
      <details>
        <summary>
          <a href="https://dev.azure.com/conda-forge/feedstock-builds/_build/latest?definitionId=15017&branchName=main">
            <img src="https://dev.azure.com/conda-forge/feedstock-builds/_apis/build/status/zig-feedstock?branchName=main">
          </a>
        </summary>
        <table>
          <thead><tr><th>Variant</th><th>Status</th></tr></thead>
          <tbody><tr>
              <td>osx_64_xtarget_osx-64zig_win_abimsvc</td>
              <td>
                <a href="https://dev.azure.com/conda-forge/feedstock-builds/_build/latest?definitionId=15017&branchName=main">
                  <img src="https://dev.azure.com/conda-forge/feedstock-builds/_apis/build/status/zig-feedstock?branchName=main&jobName=osx&configuration=osx%20osx_64_xtarget_osx-64zig_win_abimsvc" alt="variant">
                </a>
              </td>
            </tr><tr>
              <td>osx_64_xtarget_osx-arm64zig_win_abimsvc</td>
              <td>
                <a href="https://dev.azure.com/conda-forge/feedstock-builds/_build/latest?definitionId=15017&branchName=main">
                  <img src="https://dev.azure.com/conda-forge/feedstock-builds/_apis/build/status/zig-feedstock?branchName=main&jobName=osx&configuration=osx%20osx_64_xtarget_osx-arm64zig_win_abimsvc" alt="variant">
                </a>
              </td>
            </tr><tr>
              <td>osx_arm64_xtarget_osx-64zig_win_abimsvc</td>
              <td>
                <a href="https://dev.azure.com/conda-forge/feedstock-builds/_build/latest?definitionId=15017&branchName=main">
                  <img src="https://dev.azure.com/conda-forge/feedstock-builds/_apis/build/status/zig-feedstock?branchName=main&jobName=osx&configuration=osx%20osx_arm64_xtarget_osx-64zig_win_abimsvc" alt="variant">
                </a>
              </td>
            </tr><tr>
              <td>osx_arm64_xtarget_osx-arm64zig_win_abimsvc</td>
              <td>
                <a href="https://dev.azure.com/conda-forge/feedstock-builds/_build/latest?definitionId=15017&branchName=main">
                  <img src="https://dev.azure.com/conda-forge/feedstock-builds/_apis/build/status/zig-feedstock?branchName=main&jobName=osx&configuration=osx%20osx_arm64_xtarget_osx-arm64zig_win_abimsvc" alt="variant">
                </a>
              </td>
            </tr><tr>
              <td>osx_arm64_xtarget_win-64zig_win_abignu</td>
              <td>
                <a href="https://dev.azure.com/conda-forge/feedstock-builds/_build/latest?definitionId=15017&branchName=main">
                  <img src="https://dev.azure.com/conda-forge/feedstock-builds/_apis/build/status/zig-feedstock?branchName=main&jobName=osx&configuration=osx%20osx_arm64_xtarget_win-64zig_win_abignu" alt="variant">
                </a>
              </td>
            </tr><tr>
              <td>osx_arm64_xtarget_win-64zig_win_abimsvc</td>
              <td>
                <a href="https://dev.azure.com/conda-forge/feedstock-builds/_build/latest?definitionId=15017&branchName=main">
                  <img src="https://dev.azure.com/conda-forge/feedstock-builds/_apis/build/status/zig-feedstock?branchName=main&jobName=osx&configuration=osx%20osx_arm64_xtarget_win-64zig_win_abimsvc" alt="variant">
                </a>
              </td>
            </tr><tr>
              <td>osx_arm64_xtarget_win-arm64zig_win_abignu</td>
              <td>
                <a href="https://dev.azure.com/conda-forge/feedstock-builds/_build/latest?definitionId=15017&branchName=main">
                  <img src="https://dev.azure.com/conda-forge/feedstock-builds/_apis/build/status/zig-feedstock?branchName=main&jobName=osx&configuration=osx%20osx_arm64_xtarget_win-arm64zig_win_abignu" alt="variant">
                </a>
              </td>
            </tr>
          </tbody>
        </table>
      </details>
    </td>
  </tr>
</table>

Current release info
====================

| Name | Downloads | Version | Platforms |
| --- | --- | --- | --- |
| [![Conda Recipe](https://img.shields.io/badge/recipe-zig-green.svg)](https://anaconda.org/conda-forge/zig) | [![Conda Downloads](https://img.shields.io/conda/dn/conda-forge/zig.svg)](https://anaconda.org/conda-forge/zig) | [![Conda Version](https://img.shields.io/conda/vn/conda-forge/zig.svg)](https://anaconda.org/conda-forge/zig) | [![Conda Platforms](https://img.shields.io/conda/pn/conda-forge/zig.svg)](https://anaconda.org/conda-forge/zig) |
| [![Conda Recipe](https://img.shields.io/badge/recipe-zig--compiler-green.svg)](https://anaconda.org/conda-forge/zig-compiler) | [![Conda Downloads](https://img.shields.io/conda/dn/conda-forge/zig-compiler.svg)](https://anaconda.org/conda-forge/zig-compiler) | [![Conda Version](https://img.shields.io/conda/vn/conda-forge/zig-compiler.svg)](https://anaconda.org/conda-forge/zig-compiler) | [![Conda Platforms](https://img.shields.io/conda/pn/conda-forge/zig-compiler.svg)](https://anaconda.org/conda-forge/zig-compiler) |
| [![Conda Recipe](https://img.shields.io/badge/recipe-zig__impl__linux--64-green.svg)](https://anaconda.org/conda-forge/zig_impl_linux-64) | [![Conda Downloads](https://img.shields.io/conda/dn/conda-forge/zig_impl_linux-64.svg)](https://anaconda.org/conda-forge/zig_impl_linux-64) | [![Conda Version](https://img.shields.io/conda/vn/conda-forge/zig_impl_linux-64.svg)](https://anaconda.org/conda-forge/zig_impl_linux-64) | [![Conda Platforms](https://img.shields.io/conda/pn/conda-forge/zig_impl_linux-64.svg)](https://anaconda.org/conda-forge/zig_impl_linux-64) |
| [![Conda Recipe](https://img.shields.io/badge/recipe-zig__impl__linux--aarch64-green.svg)](https://anaconda.org/conda-forge/zig_impl_linux-aarch64) | [![Conda Downloads](https://img.shields.io/conda/dn/conda-forge/zig_impl_linux-aarch64.svg)](https://anaconda.org/conda-forge/zig_impl_linux-aarch64) | [![Conda Version](https://img.shields.io/conda/vn/conda-forge/zig_impl_linux-aarch64.svg)](https://anaconda.org/conda-forge/zig_impl_linux-aarch64) | [![Conda Platforms](https://img.shields.io/conda/pn/conda-forge/zig_impl_linux-aarch64.svg)](https://anaconda.org/conda-forge/zig_impl_linux-aarch64) |
| [![Conda Recipe](https://img.shields.io/badge/recipe-zig__impl__linux--ppc64le-green.svg)](https://anaconda.org/conda-forge/zig_impl_linux-ppc64le) | [![Conda Downloads](https://img.shields.io/conda/dn/conda-forge/zig_impl_linux-ppc64le.svg)](https://anaconda.org/conda-forge/zig_impl_linux-ppc64le) | [![Conda Version](https://img.shields.io/conda/vn/conda-forge/zig_impl_linux-ppc64le.svg)](https://anaconda.org/conda-forge/zig_impl_linux-ppc64le) | [![Conda Platforms](https://img.shields.io/conda/pn/conda-forge/zig_impl_linux-ppc64le.svg)](https://anaconda.org/conda-forge/zig_impl_linux-ppc64le) |
| [![Conda Recipe](https://img.shields.io/badge/recipe-zig__impl__linux--riscv64-green.svg)](https://anaconda.org/conda-forge/zig_impl_linux-riscv64) | [![Conda Downloads](https://img.shields.io/conda/dn/conda-forge/zig_impl_linux-riscv64.svg)](https://anaconda.org/conda-forge/zig_impl_linux-riscv64) | [![Conda Version](https://img.shields.io/conda/vn/conda-forge/zig_impl_linux-riscv64.svg)](https://anaconda.org/conda-forge/zig_impl_linux-riscv64) | [![Conda Platforms](https://img.shields.io/conda/pn/conda-forge/zig_impl_linux-riscv64.svg)](https://anaconda.org/conda-forge/zig_impl_linux-riscv64) |
| [![Conda Recipe](https://img.shields.io/badge/recipe-zig__impl__osx--64-green.svg)](https://anaconda.org/conda-forge/zig_impl_osx-64) | [![Conda Downloads](https://img.shields.io/conda/dn/conda-forge/zig_impl_osx-64.svg)](https://anaconda.org/conda-forge/zig_impl_osx-64) | [![Conda Version](https://img.shields.io/conda/vn/conda-forge/zig_impl_osx-64.svg)](https://anaconda.org/conda-forge/zig_impl_osx-64) | [![Conda Platforms](https://img.shields.io/conda/pn/conda-forge/zig_impl_osx-64.svg)](https://anaconda.org/conda-forge/zig_impl_osx-64) |
| [![Conda Recipe](https://img.shields.io/badge/recipe-zig__impl__osx--arm64-green.svg)](https://anaconda.org/conda-forge/zig_impl_osx-arm64) | [![Conda Downloads](https://img.shields.io/conda/dn/conda-forge/zig_impl_osx-arm64.svg)](https://anaconda.org/conda-forge/zig_impl_osx-arm64) | [![Conda Version](https://img.shields.io/conda/vn/conda-forge/zig_impl_osx-arm64.svg)](https://anaconda.org/conda-forge/zig_impl_osx-arm64) | [![Conda Platforms](https://img.shields.io/conda/pn/conda-forge/zig_impl_osx-arm64.svg)](https://anaconda.org/conda-forge/zig_impl_osx-arm64) |
| [![Conda Recipe](https://img.shields.io/badge/recipe-zig__impl__win--64-green.svg)](https://anaconda.org/conda-forge/zig_impl_win-64) | [![Conda Downloads](https://img.shields.io/conda/dn/conda-forge/zig_impl_win-64.svg)](https://anaconda.org/conda-forge/zig_impl_win-64) | [![Conda Version](https://img.shields.io/conda/vn/conda-forge/zig_impl_win-64.svg)](https://anaconda.org/conda-forge/zig_impl_win-64) | [![Conda Platforms](https://img.shields.io/conda/pn/conda-forge/zig_impl_win-64.svg)](https://anaconda.org/conda-forge/zig_impl_win-64) |
| [![Conda Recipe](https://img.shields.io/badge/recipe-zig__impl__win--arm64-green.svg)](https://anaconda.org/conda-forge/zig_impl_win-arm64) | [![Conda Downloads](https://img.shields.io/conda/dn/conda-forge/zig_impl_win-arm64.svg)](https://anaconda.org/conda-forge/zig_impl_win-arm64) | [![Conda Version](https://img.shields.io/conda/vn/conda-forge/zig_impl_win-arm64.svg)](https://anaconda.org/conda-forge/zig_impl_win-arm64) | [![Conda Platforms](https://img.shields.io/conda/pn/conda-forge/zig_impl_win-arm64.svg)](https://anaconda.org/conda-forge/zig_impl_win-arm64) |
| [![Conda Recipe](https://img.shields.io/badge/recipe-zig__linux--64-green.svg)](https://anaconda.org/conda-forge/zig_linux-64) | [![Conda Downloads](https://img.shields.io/conda/dn/conda-forge/zig_linux-64.svg)](https://anaconda.org/conda-forge/zig_linux-64) | [![Conda Version](https://img.shields.io/conda/vn/conda-forge/zig_linux-64.svg)](https://anaconda.org/conda-forge/zig_linux-64) | [![Conda Platforms](https://img.shields.io/conda/pn/conda-forge/zig_linux-64.svg)](https://anaconda.org/conda-forge/zig_linux-64) |
| [![Conda Recipe](https://img.shields.io/badge/recipe-zig__linux--aarch64-green.svg)](https://anaconda.org/conda-forge/zig_linux-aarch64) | [![Conda Downloads](https://img.shields.io/conda/dn/conda-forge/zig_linux-aarch64.svg)](https://anaconda.org/conda-forge/zig_linux-aarch64) | [![Conda Version](https://img.shields.io/conda/vn/conda-forge/zig_linux-aarch64.svg)](https://anaconda.org/conda-forge/zig_linux-aarch64) | [![Conda Platforms](https://img.shields.io/conda/pn/conda-forge/zig_linux-aarch64.svg)](https://anaconda.org/conda-forge/zig_linux-aarch64) |
| [![Conda Recipe](https://img.shields.io/badge/recipe-zig__linux--ppc64le-green.svg)](https://anaconda.org/conda-forge/zig_linux-ppc64le) | [![Conda Downloads](https://img.shields.io/conda/dn/conda-forge/zig_linux-ppc64le.svg)](https://anaconda.org/conda-forge/zig_linux-ppc64le) | [![Conda Version](https://img.shields.io/conda/vn/conda-forge/zig_linux-ppc64le.svg)](https://anaconda.org/conda-forge/zig_linux-ppc64le) | [![Conda Platforms](https://img.shields.io/conda/pn/conda-forge/zig_linux-ppc64le.svg)](https://anaconda.org/conda-forge/zig_linux-ppc64le) |
| [![Conda Recipe](https://img.shields.io/badge/recipe-zig__linux--riscv64-green.svg)](https://anaconda.org/conda-forge/zig_linux-riscv64) | [![Conda Downloads](https://img.shields.io/conda/dn/conda-forge/zig_linux-riscv64.svg)](https://anaconda.org/conda-forge/zig_linux-riscv64) | [![Conda Version](https://img.shields.io/conda/vn/conda-forge/zig_linux-riscv64.svg)](https://anaconda.org/conda-forge/zig_linux-riscv64) | [![Conda Platforms](https://img.shields.io/conda/pn/conda-forge/zig_linux-riscv64.svg)](https://anaconda.org/conda-forge/zig_linux-riscv64) |
| [![Conda Recipe](https://img.shields.io/badge/recipe-zig__linux--s390x-green.svg)](https://anaconda.org/conda-forge/zig_linux-s390x) | [![Conda Downloads](https://img.shields.io/conda/dn/conda-forge/zig_linux-s390x.svg)](https://anaconda.org/conda-forge/zig_linux-s390x) | [![Conda Version](https://img.shields.io/conda/vn/conda-forge/zig_linux-s390x.svg)](https://anaconda.org/conda-forge/zig_linux-s390x) | [![Conda Platforms](https://img.shields.io/conda/pn/conda-forge/zig_linux-s390x.svg)](https://anaconda.org/conda-forge/zig_linux-s390x) |
| [![Conda Recipe](https://img.shields.io/badge/recipe-zig__osx--64-green.svg)](https://anaconda.org/conda-forge/zig_osx-64) | [![Conda Downloads](https://img.shields.io/conda/dn/conda-forge/zig_osx-64.svg)](https://anaconda.org/conda-forge/zig_osx-64) | [![Conda Version](https://img.shields.io/conda/vn/conda-forge/zig_osx-64.svg)](https://anaconda.org/conda-forge/zig_osx-64) | [![Conda Platforms](https://img.shields.io/conda/pn/conda-forge/zig_osx-64.svg)](https://anaconda.org/conda-forge/zig_osx-64) |
| [![Conda Recipe](https://img.shields.io/badge/recipe-zig__osx--arm64-green.svg)](https://anaconda.org/conda-forge/zig_osx-arm64) | [![Conda Downloads](https://img.shields.io/conda/dn/conda-forge/zig_osx-arm64.svg)](https://anaconda.org/conda-forge/zig_osx-arm64) | [![Conda Version](https://img.shields.io/conda/vn/conda-forge/zig_osx-arm64.svg)](https://anaconda.org/conda-forge/zig_osx-arm64) | [![Conda Platforms](https://img.shields.io/conda/pn/conda-forge/zig_osx-arm64.svg)](https://anaconda.org/conda-forge/zig_osx-arm64) |
| [![Conda Recipe](https://img.shields.io/badge/recipe-zig__win--32-green.svg)](https://anaconda.org/conda-forge/zig_win-32) | [![Conda Downloads](https://img.shields.io/conda/dn/conda-forge/zig_win-32.svg)](https://anaconda.org/conda-forge/zig_win-32) | [![Conda Version](https://img.shields.io/conda/vn/conda-forge/zig_win-32.svg)](https://anaconda.org/conda-forge/zig_win-32) | [![Conda Platforms](https://img.shields.io/conda/pn/conda-forge/zig_win-32.svg)](https://anaconda.org/conda-forge/zig_win-32) |
| [![Conda Recipe](https://img.shields.io/badge/recipe-zig__win--64-green.svg)](https://anaconda.org/conda-forge/zig_win-64) | [![Conda Downloads](https://img.shields.io/conda/dn/conda-forge/zig_win-64.svg)](https://anaconda.org/conda-forge/zig_win-64) | [![Conda Version](https://img.shields.io/conda/vn/conda-forge/zig_win-64.svg)](https://anaconda.org/conda-forge/zig_win-64) | [![Conda Platforms](https://img.shields.io/conda/pn/conda-forge/zig_win-64.svg)](https://anaconda.org/conda-forge/zig_win-64) |
| [![Conda Recipe](https://img.shields.io/badge/recipe-zig__win--arm64-green.svg)](https://anaconda.org/conda-forge/zig_win-arm64) | [![Conda Downloads](https://img.shields.io/conda/dn/conda-forge/zig_win-arm64.svg)](https://anaconda.org/conda-forge/zig_win-arm64) | [![Conda Version](https://img.shields.io/conda/vn/conda-forge/zig_win-arm64.svg)](https://anaconda.org/conda-forge/zig_win-arm64) | [![Conda Platforms](https://img.shields.io/conda/pn/conda-forge/zig_win-arm64.svg)](https://anaconda.org/conda-forge/zig_win-arm64) |

Installing zig
==============

Installing `zig` from the `conda-forge/label/zig_dev` channel can be achieved by adding `conda-forge/label/zig_dev` to your channels with:

```
conda config --add channels conda-forge/label/zig_dev
conda config --set channel_priority strict
```

How to use
----------

<details>
<summary>With conda</summary>

```
conda install zig zig-compiler zig_impl_linux-64 zig_impl_linux-aarch64 zig_impl_linux-ppc64le zig_impl_linux-riscv64 zig_impl_osx-64 zig_impl_osx-arm64 zig_impl_win-64 zig_impl_win-arm64 zig_linux-64 zig_linux-aarch64 zig_linux-ppc64le zig_linux-riscv64 zig_linux-s390x zig_osx-64 zig_osx-arm64 zig_win-32 zig_win-64 zig_win-arm64
```

</details>

<details>
<summary>With mamba</summary>

```
mamba install zig zig-compiler zig_impl_linux-64 zig_impl_linux-aarch64 zig_impl_linux-ppc64le zig_impl_linux-riscv64 zig_impl_osx-64 zig_impl_osx-arm64 zig_impl_win-64 zig_impl_win-arm64 zig_linux-64 zig_linux-aarch64 zig_linux-ppc64le zig_linux-riscv64 zig_linux-s390x zig_osx-64 zig_osx-arm64 zig_win-32 zig_win-64 zig_win-arm64
```

</details>

<details>
<summary>With pixi</summary>

```
# for adding to your local project
pixi add zig zig-compiler zig_impl_linux-64 zig_impl_linux-aarch64 zig_impl_linux-ppc64le zig_impl_linux-riscv64 zig_impl_osx-64 zig_impl_osx-arm64 zig_impl_win-64 zig_impl_win-arm64 zig_linux-64 zig_linux-aarch64 zig_linux-ppc64le zig_linux-riscv64 zig_linux-s390x zig_osx-64 zig_osx-arm64 zig_win-32 zig_win-64 zig_win-arm64
# for installing globally
pixi global install zig zig-compiler zig_impl_linux-64 zig_impl_linux-aarch64 zig_impl_linux-ppc64le zig_impl_linux-riscv64 zig_impl_osx-64 zig_impl_osx-arm64 zig_impl_win-64 zig_impl_win-arm64 zig_linux-64 zig_linux-aarch64 zig_linux-ppc64le zig_linux-riscv64 zig_linux-s390x zig_osx-64 zig_osx-arm64 zig_win-32 zig_win-64 zig_win-arm64
```

</details>

Search package versions
-----------------------

It is possible to list all of the versions of `zig` available on your platform:

<details>
<summary>With conda</summary>

```
conda search zig --channel conda-forge/label/zig_dev
```

</details>

<details>
<summary>With mamba</summary>

```
mamba search zig --channel conda-forge/label/zig_dev
```

</details>

<details>
<summary>With pixi</summary>

```
pixi search zig --channel conda-forge/label/zig_dev
```

</details>

<details>
<summary>With mamba repoquery, which may provide more information</summary>

```
# Search all versions available on your platform:
mamba repoquery search zig --channel conda-forge/label/zig_dev

# List packages depending on `zig`:
mamba repoquery whoneeds zig --channel conda-forge/label/zig_dev

# List dependencies of `zig`:
mamba repoquery depends zig --channel conda-forge/label/zig_dev
```

</details>



About conda-forge
=================

[![Powered by
NumFOCUS](https://img.shields.io/badge/powered%20by-NumFOCUS-orange.svg?style=flat&colorA=E1523D&colorB=007D8A)](https://numfocus.org)

conda-forge is a community-led conda channel of installable packages.
In order to provide high-quality builds, the process has been automated into the
conda-forge GitHub organization. The conda-forge organization contains one repository
for each of the installable packages. Such a repository is known as a *feedstock*.

A feedstock is made up of a conda recipe (the instructions on what and how to build
the package) and the necessary configurations for automatic building using freely
available continuous integration services. Thanks to the awesome service provided by
[Azure](https://azure.microsoft.com/en-us/services/devops/) and [GitHub](https://github.com/)
it is possible to build and upload installable packages to the
[conda-forge](https://anaconda.org/conda-forge) [anaconda.org](https://anaconda.org/)
channel for Linux, Windows and OSX respectively.

To manage the continuous integration and simplify feedstock maintenance,
[conda-smithy](https://github.com/conda-forge/conda-smithy) has been developed.
Using the ``conda-forge.yml`` within this repository, it is possible to re-render all of
this feedstock's supporting files (e.g. the CI configuration files) with ``conda smithy rerender``.

For more information, please check the [conda-forge documentation](https://conda-forge.org/docs/).

Terminology
===========

**feedstock** - the conda recipe (raw material), supporting scripts and CI configuration.

**conda-smithy** - the tool which helps orchestrate the feedstock.
                   Its primary use is in the construction of the CI ``.yml`` files
                   and simplify the management of *many* feedstocks.

**conda-forge** - the place where the feedstock and smithy live and work to
                  produce the finished article (built conda distributions)


Updating zig-feedstock
======================

If you would like to improve the zig recipe or build a new
package version, please fork this repository and submit a PR. Upon submission,
your changes will be run on the appropriate platforms to give the reviewer an
opportunity to confirm that the changes result in a successful build. Once
merged, the recipe will be re-built and uploaded automatically to the
`conda-forge` channel, whereupon the built conda packages will be available for
everybody to install and use from the `conda-forge` channel.
Note that all branches in the conda-forge/zig-feedstock are
immediately built and any created packages are uploaded, so PRs should be based
on branches in forks, and branches in the main repository should only be used to
build distinct package versions.

In order to produce a uniquely identifiable distribution:
 * If the version of a package **is not** being increased, please add or increase
   the [``build/number``](https://docs.conda.io/projects/conda-build/en/latest/resources/define-metadata.html#build-number-and-string).
 * If the version of a package **is** being increased, please remember to return
   the [``build/number``](https://docs.conda.io/projects/conda-build/en/latest/resources/define-metadata.html#build-number-and-string)
   back to 0.

Feedstock Maintainers
=====================

* [@MementoRC](https://github.com/MementoRC/)
* [@tdejager](https://github.com/tdejager/)
* [@xmnlab](https://github.com/xmnlab/)

