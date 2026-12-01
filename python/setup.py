#!/usr/bin/env python3
# -*- coding: utf-8 -*-
#
# Python Bindings for libeastwood
#
# Copyright (c) 2009 Per Øyvind Karlsen <proyvind@moondrake.org>
#
# This library is free software; you can redistribute it and/or
# modify it under the terms of the GNU General Public
# License as published by the Free Software Foundation; either
# version 2 of the License, or (at your option) any later version.
#
# This library is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
# Lesser General Public License for more details.
#
# You should have received a copy of the GNU General Public
# License along with this library; if not, write to the Free Software
# Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
#
import sys, os
from setuptools import setup, Extension

descr = "Python bindings for libeastwood"
long_descr = """PyEastwood provides a python interface for the libeastwood
library to read and write several data formats used by old Westwood games."""
version = '1.0.0'
version_define = [('VERSION', '"%s"' % version)]

modules = ['eastwood']
c_files = [
        'pyaudfile.cpp',
        'pycpsfile.cpp',
        'pyeastwood.cpp',
        'pyemcfile.cpp',
        'pyfntfile.cpp',
        'pyicnfile.cpp',
        'pyinifile.cpp',
        'pyisofile.cpp',
        'pymapfile.cpp',
        'pypakfile.cpp',
        'pypalfile.cpp',
        'pypcxfile.cpp',
        'pypalette.cpp',
        'pyshpfile.cpp',
        'pysound.cpp',
        'pystringfile.cpp',
        'pysurface.cpp',
        'pytmpfile.cpp',
        'pyvocfile.cpp',
        'pyvqpfile.cpp',
        'pywsafile.cpp',
        'pyxmifile.cpp'
        ]
c_files = [os.path.join("src", name) for name in c_files]

compile_args = []
link_args = []
libraries = ['eastwood']
if os.name != 'nt':
    compile_args.extend(['-fno-strict-aliasing', '-I../include', '-std=gnu++2c'])
    warnflags = ['-Wall', '-Wextra', '-pedantic', '-Weffc++']
    compile_args.extend(warnflags)
else:
    compile_args.extend(['/I../include', '/std:c++latest'])


extens=[Extension('pyeastwood', c_files, extra_compile_args=compile_args, libraries=libraries, extra_link_args=link_args, define_macros=version_define)]

setup(
    name = 'pyeastwood',
    version = version,
    description = descr,
    author = 'Per Øyvind Karlsen',
    author_email = 'proyvind@moondrake.org',
    url = 'https://github.com/libeastwood/libeastwood',
    license = 'GPL 2',
    keywords = 'westwood game data format',
    long_description = long_descr,
    platforms = sys.platform,
    classifiers = [
        'Development Status :: 5 - Production/Stable',
        'Programming Language :: Python :: 3',
        'Topic :: Software Development :: Libraries :: Python Modules',
        'Intended Audience :: Developers',
        'License :: OSI Approved :: GNU General Public License (GPL)',
    ],
    py_modules = modules,
    ext_modules = extens,
    python_requires = '>=3.9',
    entry_points = {'console_scripts': ['eastwood=eastwood:main']}
)

# vim:ts=4:sw=4:et
